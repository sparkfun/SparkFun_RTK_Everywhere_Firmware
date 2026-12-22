# User Profiles Menu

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

![List of user profiles](<./img/Terminal/SparkFun RTK Everywhere - User Profiles Menu.png>)
<figcaption markdown>
User Profiles Menu in the serial interface on an RTK Torch
</figcaption>
</figure>


<figure markdown>

![List of user profiles](<./img/WiFi Config/SparkFun RTK Profiles Menu.png>)
<figcaption markdown>
Profile Configuration in Web Config
</figcaption>
</figure>

Profiles are a very powerful feature. A profile is a complete copy of all the settings on the RTK product. Switching profiles changes all the settings in one step. This is handy for creating a complex setup for surveying, and a different setup for an NTRIP-enabled base station. Rather than changing the variety of parameters, a user can simply switch profiles.

Open the **User Profiles** menu with `u) Configure User Profiles` from the main menu. Up to eight profiles are available:

- **1-8** - Select a profile. Its settings become the active settings.
- **c** - Copy the current profile to the next empty slot. This is the easiest way to start a new profile from a working setup.
- **d** - Delete the current profile, after a 'y' to confirm.
- **n** - Edit the current profile's name (1 to 49 characters).
- **p** - Print a profile to the terminal. See [Print Profile](#print-profile).
- **r** - Set the current profile to factory defaults, after a 'y' to confirm. The other profiles are not changed.

The **Profile Configuration** section of Web Config does the same: select a profile, edit its name, and use **Copy**, **Delete** or **Reset**.

## User Profile Selection via Display

<figure markdown>

![Profiles in the display setup menu](<./img/Displays/SparkFun RTK Display - Profile Selection.png>)
<figcaption markdown>
Profiles in the setup menu of a 128x64 display. The active profile is marked with '>'.
</figcaption>
</figure>

On devices that have a display, if more than one profile is defined, the profiles are listed in the setup menu after the modes, and selected with the **Power/Setup** button. Each profile is marked with '-', and the active profile with '>'. A profile's name is cut to fit the display: the first 16 characters on the 1.3-inch display of the RTK EVK and RTK Postcard, and the first 8 on the 0.96-inch display of the RTK Facet mosaic. Once a profile has been selected, the device will reboot using that profile.

The active profile can also be read over the [command line interface](configure_with_cli.md#status-values) with `$SPGET,profileNumber`.

## Print Profile

A profile can be printed to the terminal. This dumps the entire settings file and can be helpful for debugging or getting support.

<figure markdown>

![Printing a profile](<./img/Terminal/SparkFun RTK Profiles Print.png>)
<figcaption markdown>
Printing a Profile
</figcaption>
</figure>