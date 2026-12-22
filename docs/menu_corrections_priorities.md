# Corrections Priorities

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- TX2: :material-radiobox-marked:{ .support-full title="Feature Supported" }

</div>

<figure markdown>
![RTK Corrections Priorities Menu](./img/Terminal/SparkFun RTK Everywhere - Corrections Priorities Menu.png)
<figcaption markdown>
RTK Corrections Priorities Menu
</figcaption>
</figure>

To achieve an RTK Fix, SparkFun RTK products must be provided with a correction source. An RTK device can obtain corrections from a variety of sources. Below is the list of possible sources (not all platforms support all sources) and their default priorities. These defaults generally follow the rule that a shorter baseline between Rover and Base leads to more accurate, and therefore more valuable, correction data:

- External Radio (100m [OSR](correction_sources.md#osr-vs-ssr) Baseline) - Two packet radios communicating directly between a Rover and Base
- ESP-NOW (100m OSR Baseline) - Two RTK devices communicating directly between a Rover and Base over the built-in 2.4GHz radios
- LoRa Radio (1km OSR Baseline) - Two RTK devices communicating directly between a Rover and Base over the built-in LoRa radios (RTK Torch only)
- Bluetooth (10+km OSR/SSR Baseline) - A Rover obtaining corrections over Bluetooth to a phone/tablet that has an NTRIP Client
- USB (10+km OSR/SSR Baseline) - A Rover obtaining corrections over USB from a computer, phone or tablet that has an NTRIP Client
- TCP (NTRIP) (10+km OSR/SSR Baseline) - A Rover obtaining corrections over WiFi to a NTRIP Caster
- PPP HAS/B2b - A Rover obtaining Precise Point Positioning corrections directly from the Galileo HAS or BeiDou B2b signals (supported platforms only)
- L-Band (100km SSR Baseline) - A Rover obtaining corrections from a geosynchronous satellite. The PointPerfect L-Band service has ended, so this source is not currently used.
- IP (PointPerfect/MQTT) - Not currently used. [PointPerfect Flex](using_pointperfect_flex.md) corrections arrive through the TCP (NTRIP) source.

The *Corrections Priorities* menu allows a user to specify which correction source should be given priority. For example, if corrections are provided through ESP-NOW and TCP (NTRIP) simultaneously, the corrections from TCP (NTRIP) will be discarded because the ESP-NOW source has a higher priority. This prevents the RTK engine from receiving potentially mixed correction signals.

In the serial terminal menu, pressing the uppercase letter next to a source raises it one place, and the lowercase letter lowers it one place.

Additionally, this menu gives visibility into which corrections are currently being received (*active*, with the time since they were last seen) and which one is being used by the RTK engine (marked with the \*). In the image above, corrections are arriving over TCP (NTRIP).

The *Correction source lifetime in seconds* setting dictates how many seconds an active source must be silent before it is marked as inactive. The default is 30 seconds, and 5 to 120 seconds is accepted.

The same information can be read by an app over the [command line interface](configure_with_cli.md#getting-correction-source-status), and reported periodically in the GNSS data stream as a [`$PSPNCOR` system message](menu_messages.md#system-messages).

In Web Config, only the sources the device supports are listed:

- Clicking a source increases its priority
- Clicking the highest priority source makes it the lowest priority
- Clicking 'Reset to Defaults' will restore the priorities to their default setting
- Click 'Save Configuration', then 'Exit and Reset' to save the changes

<figure markdown>
![RTK Corrections Priorities Web Config](./img/WiFi Config/SparkFun RTK Corrections Priority.gif)
<figcaption markdown>
</figcaption>
</figure>

Please see [Correction Sources](correction_sources.md) for a description of where to obtain corrections.

Please also see [Corrections Source Icons](./displays.md#corrections-source-icons) for details of the corrections source icon displayed on the OLED.
