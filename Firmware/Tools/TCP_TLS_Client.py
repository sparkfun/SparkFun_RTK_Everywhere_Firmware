######################################################################################
#
# TCP_TLS_Client.py
#
# Connect to an RTK device's TCP Server and show the incoming data, either
# unencrypted or with TLS and the client token (see docs/menu_tcp_udp.md,
# "TCP Server TLS").
#
#   python TCP_TLS_Client.py
#
# Plain TCP: enter the device's IP address and port, then Connect.
#
# Secure: Pair once over the plain connection (or paste the reply to
# $SPEXE,TCPPAIR sent over USB or Bluetooth), then Connect with Secure checked.
# The client checks the device's certificate fingerprint, then sends the token.
#
# Uses only the Python standard library.
#
######################################################################################

import hashlib
import queue
import socket
import ssl
import threading
import time
import tkinter as tk
from functools import reduce
from tkinter import scrolledtext


def frame(command):
    """Add the $ and *checksum framing to a CLI command."""
    checksum = reduce(lambda a, c: a ^ ord(c), command, 0)
    return f"${command}*{checksum:02X}\r\n".encode()


def fingerprint_of(der):
    digest = hashlib.sha256(der).hexdigest().upper()
    return ":".join(digest[i:i + 2] for i in range(0, 64, 2))


def parse_pair_reply(text):
    """Return (token, fingerprint) from a $SPEXE,TCPPAIR,...,OK reply, or None."""
    start = text.find("$SPEXE,TCPPAIR,")
    if start < 0:
        return None
    fields = text[start:].split("*")[0].strip().split(",")
    if len(fields) != 5 or fields[4] != "OK" or not fields[2].startswith("rtk_"):
        return None
    return fields[2], fields[3]


class Connection(threading.Thread):
    """Runs one connection or pairing in the background and reports through a queue."""

    def __init__(self, events, host, port, secure, token, fingerprint, pair):
        super().__init__(daemon=True)
        self.events = events
        self.host, self.port = host, port
        self.secure, self.token, self.fingerprint, self.pair = secure, token, fingerprint, pair
        self.sock = None
        self.stopping = False

    def say(self, text):
        self.events.put(("status", text))

    def data(self, text):
        self.events.put(("data", text))

    def stop(self):
        self.stopping = True
        try:
            self.sock.close()
        except Exception:
            pass

    def read_until(self, marker, seconds):
        self.sock.settimeout(0.2)
        received = b""
        end = time.time() + seconds
        while time.time() < end and marker not in received and not self.stopping:
            try:
                chunk = self.sock.recv(4096)
            except (socket.timeout, TimeoutError):
                continue
            if not chunk:
                break
            received += chunk
        return received

    def run(self):
        try:
            self.say(f"Connecting to {self.host}:{self.port}...")
            self.sock = socket.create_connection((self.host, self.port), timeout=10)
        except ConnectionRefusedError:
            self.say("Refused: nothing is listening there. Is the TCP Server enabled, the port right, "
                     "and this computer on the device's network?")
            self.events.put(("done", None))
            return
        except OSError as error:
            self.say(f"Could not connect: {error}. Check the IP address and that this computer is on the "
                     "device's network.")
            self.events.put(("done", None))
            return

        try:
            if self.pair:
                self.run_pair()
            else:
                self.run_stream()
        except OSError as error:
            if not self.stopping:
                self.say(f"Connection lost: {error}")
        finally:
            try:
                self.sock.close()
            except Exception:
                pass
            self.events.put(("done", None))

    def run_pair(self):
        self.say("Connected (plain TCP). Waiting 2.5 seconds of quiet before the +++ escape...")
        time.sleep(2.5)
        self.read_until(b"\x00", 0.1)
        self.sock.sendall(b"+++")
        self.read_until(b"\x00", 2)
        self.say("Opening the serial menu...")
        self.sock.sendall(b"\r")
        if b"x) Exit" not in self.read_until(b"x) Exit", 5):
            self.say("The device did not open its menu. Is the server still plain TCP (not TLS)?")
            return
        self.read_until(b"\x00", 0.5)
        self.say("Entering the command interface and sending $SPEXE,TCPPAIR...")
        self.sock.sendall(b"+\r")
        self.read_until(b"COMMAND MODE", 5)
        self.sock.sendall(frame("SPEXE,TCPPAIR"))
        reply = self.read_until(b"$SPEXE,TCPPAIR,", 30)
        reply += self.read_until(b"\r\n", 3)
        result = parse_pair_reply(reply.decode(errors="replace"))
        if result:
            self.events.put(("paired", result))
            self.say("Paired. The device switched to TLS and dropped this plain connection. "
                     "Check Secure and Connect.")
        else:
            line = [l for l in reply.decode(errors="replace").splitlines() if "TCPPAIR" in l]
            self.say("Pairing failed: " + (line[-1] if line else "no reply"))

    def run_stream(self):
        if self.secure:
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
            context.check_hostname = False
            context.verify_mode = ssl.CERT_NONE  # Checked by the pinned fingerprint below
            try:
                start = time.time()
                self.sock = context.wrap_socket(self.sock)
            except ssl.SSLError as error:
                self.say(f"TLS handshake failed ({error.reason}). Is TLS enabled on the device?")
                return
            got = fingerprint_of(self.sock.getpeercert(binary_form=True))
            if got != self.fingerprint.strip().upper():
                self.say("STOPPED: the certificate fingerprint does not match. This is not the device you "
                         "paired with, or its certificate was replaced. Nothing was sent.")
                return
            self.sock.sendall(self.token.strip().encode() + b"\n")
            self.say(f"TLS {self.sock.version()} in {time.time() - start:.1f} s, fingerprint matches, "
                     "token sent. Waiting for data...")
        else:
            self.say("Connected (plain TCP, unencrypted). Waiting for data...")

        self.sock.settimeout(1)
        total = 0
        started = time.time()
        while not self.stopping:
            try:
                chunk = self.sock.recv(4096)
            except (socket.timeout, TimeoutError):
                if total == 0 and time.time() - started > 4:
                    self.say("No data yet. If the device uses TLS, check Secure. A plain client is dropped "
                             "after 10 seconds.")
                    started = time.time() + 1e9
                continue
            except (ssl.SSLError, ConnectionResetError, ConnectionAbortedError):
                chunk = b""  # Windows reports the device closing the socket as a reset
            if not chunk:
                if self.stopping:
                    return
                if self.secure and total == 0:
                    self.say("The device closed the connection without sending data: the token was "
                             "rejected (wrong token, or the device was paired again or unpaired).")
                elif total == 0:
                    self.say("The device closed the connection without sending data. It probably "
                             "requires TLS: check Secure.")
                else:
                    self.say(f"The device closed the connection after {total} bytes.")
                return
            if total == 0:
                self.say("Receiving data" + (" (encrypted)" if self.secure else " (unencrypted)"))
            total += len(chunk)
            self.data(chunk.decode(errors="replace"))


class App:
    def __init__(self, root):
        self.root = root
        self.events = queue.Queue()
        self.connection = None
        root.title("RTK TCP Client")

        form = tk.Frame(root, padx=8, pady=8)
        form.pack(fill="x")
        self.host = self.entry(form, "Device IP address", 0, "192.168.4.1", 18)
        self.port = self.entry(form, "Port", 1, "2948", 8)
        self.secure = tk.BooleanVar(value=False)
        tk.Checkbutton(form, text="Secure (TLS + client token)", variable=self.secure,
                       command=self.update_fields).grid(row=2, column=1, sticky="w")
        self.token = self.entry(form, "Client token", 3, "", 72)
        self.fingerprint = self.entry(form, "Certificate fingerprint", 4, "", 72)
        self.reply = self.entry(form, "Or paste the TCPPAIR reply", 5, "", 72)
        self.reply.bind("<KeyRelease>", self.reply_pasted)
        self.reply.bind("<<Paste>>", lambda e: root.after(50, self.reply_pasted))

        buttons = tk.Frame(root, padx=8)
        buttons.pack(fill="x")
        self.connect_button = tk.Button(buttons, text="Connect", width=12, command=self.connect)
        self.connect_button.pack(side="left")
        tk.Button(buttons, text="Disconnect", width=12, command=self.disconnect).pack(side="left", padx=4)
        tk.Button(buttons, text="Pair (over plain TCP)", command=self.pair).pack(side="left", padx=12)
        tk.Button(buttons, text="Clear", command=lambda: self.output.delete("1.0", "end")).pack(side="right")

        self.status = tk.Label(root, text="Not connected", anchor="w", justify="left", wraplength=760,
                               padx=8, pady=6, fg="#204080")
        self.status.pack(fill="x")
        self.output = scrolledtext.ScrolledText(root, width=110, height=28, font=("Consolas", 9))
        self.output.pack(fill="both", expand=True, padx=8, pady=(0, 8))

        self.update_fields()
        root.after(50, self.poll)

    def entry(self, parent, label, row, value, width):
        tk.Label(parent, text=label).grid(row=row, column=0, sticky="e", padx=4, pady=2)
        widget = tk.Entry(parent, width=width, font=("Consolas", 9))
        widget.insert(0, value)
        widget.grid(row=row, column=1, sticky="w", pady=2)
        return widget

    def update_fields(self):
        state = "normal" if self.secure.get() else "disabled"
        for widget in (self.token, self.fingerprint, self.reply):
            widget.config(state=state)

    def reply_pasted(self, _event=None):
        result = parse_pair_reply(self.reply.get())
        if result:
            self.fill_pairing(*result)
            self.set_status("Token and fingerprint taken from the pairing reply.")

    def fill_pairing(self, token, fingerprint):
        self.secure.set(True)
        self.update_fields()
        for widget, value in ((self.token, token), (self.fingerprint, fingerprint)):
            widget.delete(0, "end")
            widget.insert(0, value)

    def set_status(self, text):
        self.status.config(text=text)
        self.output.insert("end", f"\n--- {text}\n")
        self.output.see("end")

    def start(self, pair):
        self.disconnect()
        try:
            port = int(self.port.get())
        except ValueError:
            self.set_status("The port must be a number.")
            return
        if self.secure.get() and not pair:
            if not self.token.get().strip().startswith("rtk_") or len(self.fingerprint.get().strip()) != 95:
                self.set_status("Secure needs the client token (rtk_...) and the 95-character fingerprint "
                                "from pairing.")
                return
        self.connection = Connection(self.events, self.host.get().strip(), port, self.secure.get(),
                                     self.token.get(), self.fingerprint.get(), pair)
        self.connection.start()

    def connect(self):
        self.start(pair=False)

    def pair(self):
        self.start(pair=True)

    def disconnect(self):
        if self.connection and self.connection.is_alive():
            self.connection.stop()
            self.connection.join(2)
            self.set_status("Disconnected")
        self.connection = None

    def poll(self):
        while not self.events.empty():
            kind, value = self.events.get_nowait()
            if kind == "status":
                self.set_status(value)
            elif kind == "data":
                self.output.insert("end", value.replace("\r", ""))
                if int(self.output.index("end-1c").split(".")[0]) > 3000:
                    self.output.delete("1.0", "500.0")
                self.output.see("end")
            elif kind == "paired":
                self.fill_pairing(*value)
        self.root.after(50, self.poll)


if __name__ == "__main__":
    root = tk.Tk()
    App(root)
    root.mainloop()
