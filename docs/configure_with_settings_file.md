# Configure with Settings File

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

<figure markdown>
![The start of an EVK settings file in a text editor](./img/SparkFun RTK Settings File.png)
<figcaption markdown>
SparkFun RTK Settings File
</figcaption>
</figure>

All device settings are stored both in internal memory and an SD card (if supported and if one is detected). The device will load the latest settings at each power on. If there is a discrepancy between the internal settings and an external settings file then the external settings file will be used. This allows a collection of RTK products to be identically configured using one 'golden' settings file loaded onto an SD card.

All system configuration can be done by editing the *SFE_[Platform]_Settings_0.txt* file (example shown above) where [Platform] is EVK or Postcard, and 0 is the profile number (0 to 7, for Profiles 1 to 8). This file is created when a microSD card is installed.

The settings are clear text, but there are no safety guards against setting illegal states. Use this method only if you are comfortable checking each value you change.

Keep in mind:

- Not all devices have an SD card slot (for example, the RTK Torch), and those devices do not support this configuration method.
- The settings file contains hundreds of settings.
- The SD card file "SFE_EVK_Settings_0.txt" is used for Profile 1, SD card file "SFE_EVK_Settings_1.txt" is used for Profile 2, and so on up to Profile 8.

- When switching to a new profile, the settings file on the SD card with all settings will be created or updated. The internal settings will not be updated until you switch to the profile. Additionally, the file for a particular profile will not be created on the SD card until you switch to that profile.
- It is not necessary that the settings file on the SD card have all of the settings.
- A settings file written by the device starts with `settingsFileHasCrc=1` and ends with a 4-byte checksum. If you edit a file the device wrote, change that line to `settingsFileHasCrc=0` (or delete the line) before saving. Otherwise the checksum no longer matches and the device ignores the whole file. A file you create yourself without that line is loaded without a checksum check.
- Passwords and keys (any setting whose name ends in `Password`, `UserPW` or `MountPointPW`) are not written to the SD card. A settings file that contains them is still loaded, but the next time the device saves its settings it rewrites the file without them. Inside the device, passwords are stored encrypted.

For example, if you only wanted to set up two wireless networks for **Profile 2** on an RTK EVK, you could create a file named `SFE_EVK_Settings_1.txt` that only contained the following settings:

	profileName=a name you choose
	enableTcpServer=1
	wifiNetwork_0SSID=your SSID name 1
	wifiNetwork_0Password=your SSID password 1
	wifiNetwork_1SSID=your SSID name 2
	wifiNetwork_1Password=your SSID password 2
	wifiConfigOverAP=0

These settings on the SD card will overwrite the settings in the device's internal memory. Once you select this profile on the device, the SD card file will be overwritten with all of the merged settings.

## Forcing a Factory Reset

<figure markdown>
![Setting size of settings to -1 to force reset](./img/SparkFun RTK Settings File - Factory Reset.png)
<figcaption markdown>
</figcaption>
</figure>

If the device has been configured into an unknown state the device can be reset to factory defaults. Power down the RTK device and remove the SD card. Using a computer and an SD card reader, open the SFE_[Platform]_Settings_0.txt file where [Platform] is EVK or Postcard, and 0 is the profile number (0 to 7). Modify the **sizeOfSettings** value to -1 and save the file to the SD card. Reinsert the SD card into the RTK unit and power up the device. Upon power up, the device will display 'Factory Reset' while it clears the settings.

A device may have multiple profiles, that is, multiple settings files (SFE_EVK_Settings_**0**.txt, SFE_EVK_Settings_**1**.txt, etc). All settings files found on the SD card must be modified to guarantee the factory reset.
