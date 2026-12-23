# Configure from Display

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
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

<figure markdown>
![Configuring from the display](./img/DisplayConfig/SparkFun RTK Everywhere Menu on Display.png)
<figcaption markdown>
Configuration from the Display
</figcaption>
</figure>

On devices that have an external display, pressing buttons can navigate through a limited set of menus and options.

## Menu Items

The menu shows the following items, in this order. Only the items the device supports are shown.

| Item | Description |
|---|---|
| **Rover** | Switch to [Rover](menu_system.md) mode |
| **Base** | Switch to [Base](menu_base.md) mode, using the configured survey-in or fixed base setup |
| **BaseCast** | Switch to [Base Caster](menu_base.md#base-cast) mode |
| **BaseAssist** | Start a fixed base at the position the device is reporting now |
| **NTP** | Switch to [NTP Server](menu_ntp.md) mode. Shown on devices with Ethernet |
| **Config** | Start [Web Config](configure_with_browser.md) |
| **E-Pair** | Start [ESP-NOW pairing](menu_radios.md#pairing) |
| *Profile names* | Switch to another [profile](menu_userprofiles.md). Shown only when more than one profile is in use |
| **Exit** | Close the menu without changing anything |

## RTK EVK

<figure markdown>
![EVK front face](./img/DisplayConfig/SparkFun RTK Everywhere EVK Front.png)
<figcaption markdown>
Front face of the RTK EVK
</figcaption>
</figure>

The RTK EVK has a 1.3" OLED with a MODE button and a recessed RESET button. 

* Pressing the button will display the configuration menu. 
* Single-tapping the button will advance the menu. 
* Double-tapping the button will select the highlighted item. 
* If there is no button press for 10 seconds, the menu closes and the device returns to the mode it was in. 
* Pressing the reset button will immediately reset the system.

## RTK Facet mosaic

<figure markdown>
![Facet mosaic front face](./img/DisplayConfig/SparkFun RTK Everywhere mosaic Front.png)
<figcaption markdown>
Front face of the RTK Facet mosaic
</figcaption>
</figure>

The RTK Facet mosaic has a 0.96" OLED with a single POWER/SETUP button. 

* Pressing the button will display the configuration menu. 
* Single-tapping the button will advance the menu. 
* Double-tapping the button will select the highlighted item. 
* If there is no button press for 10 seconds, the menu closes and the device returns to the mode it was in.

## RTK Postcard

<figure markdown>
![Postcard with display](./img/DisplayConfig/SparkFun RTK Everywhere Postcard Display.png)
<figcaption markdown>
Portability shield shown mounted to the RTK Postcard
</figcaption>
</figure>

The RTK Postcard comes without a display. If a user elects to add the [Portability Shield](https://www.sparkfun.com/sparkfun-portability-shield.html), a 1.3" OLED and 5-way joystick are enabled as shown above. A [Navigation Switch Cover](https://www.sparkfun.com/sparkfun-navigation-switch-cover-set.html) is also shown. 

* Any press of the joystick will open the menu. 
* Pressing down or right will move forward a menu item. 
* Pressing up or left will move back a menu item. 
* Pressing in the middle of the joystick will select. 
* If there is no button press for 10 seconds, the menu closes and the device returns to the mode it was in.
