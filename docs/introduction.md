# Introduction

The SparkFun RTK Everywhere products are exceptional GNSS receivers out-of-box and can be used with little or no configuration. This RTK Everywhere Product Manual provides detailed descriptions of all the available features of the RTK products.

The line of RTK Everywhere products offered by SparkFun all run identical firmware. The [RTK Everywhere firmware](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware) and this guide cover the following products:

<div class="grid cards" markdown>

-   <figure markdown>

	[![Product Image](./img/SparkFun_RTK_EVK.png)](https://www.sparkfun.com/sparkfun-rtk-evk.html "Go to Product Page")
	<figcaption markdown>

	[SparkFun RTK EVK (GPS-24342)](https://www.sparkfun.com/sparkfun-rtk-evk.html)
	</figcaption>
	</figure>

	<center>

	[Quickstart Guide](quickstart-evk.md){ .md-button .md-button--primary }
	</center>

	<center>

	[Hookup Guide](https://docs.sparkfun.com/SparkFun_RTK_EVK/){ .md-button .md-button--primary }
	</center>

-   <figure markdown>

	[![Product Image](./img/SparkFun-RTK-Facet-Mosaic-L-Band.jpg)](https://www.sparkfun.com/sparkpnt-rtk-facet-mosaic.html "Go to Product Page")
	<figcaption markdown>

	[SparkPNT RTK Facet mosaic (GPS-29688)](https://www.sparkfun.com/sparkpnt-rtk-facet-mosaic.html)
	</figcaption>
	</figure>

	<center>

	[Quickstart Guide](quickstart-facet-mosaic.md){ .md-button .md-button--primary }
	</center>

	<center>

	[Hookup Guide](https://docs.sparkfun.com/SparkFun_RTK_Facet_mosaic/){ .md-button .md-button--primary }
	</center>

</div>
<div class="grid cards" markdown>

-   <figure markdown>

	[![Product Image](./img/SparkFun_RTK_Postcard.png)](https://www.sparkfun.com/sparkfun-rtk-postcard.html "Go to Product Page")
	<figcaption markdown>

	[SparkFun RTK Postcard (GPS-26916)](https://www.sparkfun.com/sparkfun-rtk-postcard.html)
	</figcaption>
	</figure>

	<center>

	[Quickstart Guide](quickstart-postcard.md){ .md-button .md-button--primary }
	</center>

	<center>

	[Hookup Guide](https://docs.sparkfun.com/SparkFun_RTK_Postcard/){ .md-button .md-button--primary }
	</center>

-   <figure markdown>

	[![Product Image](./img/SparkFun_RTK_Torch.png)](https://www.sparkfun.com/sparkfun-rtk-torch.html "Go to Product Page")
	<figcaption markdown>

	[SparkFun RTK Torch (GPS-25662)](https://www.sparkfun.com/sparkfun-rtk-torch.html)
	</figcaption>
	</figure>

	<center>

	[Quickstart Guide](quickstart-torch.md){ .md-button .md-button--primary }
	</center>

	<center>

	[Hookup Guide](https://docs.sparkfun.com/SparkFun_RTK_Torch/){ .md-button .md-button--primary }
	</center>

</div>

Other SparkPNT products run this same firmware but are documented separately, including the [SparkPNT TX2](https://docs.sparkpnt.com/TX2/) and the Facet FP family. See [docs.sparkpnt.com](https://docs.sparkpnt.com/) for their manuals.

Depending on the hardware platform different features may or may not be supported. We will denote each product in each section so that you know what is supported.

There are multiple ways to configure an RTK product:

- [Bluetooth](configure_with_bluetooth.md) - Good for in-field changes
- [Browser](configure_with_browser.md) - A configuration web page served over WiFi. Good for in-field changes
- [Serial Terminal](configure_with_serial.md) - Requires a computer but allows for all configuration settings
- [Command Line Interface](configure_with_cli.md) - `$SP` commands for apps and scripts, over USB or Bluetooth
- [Settings File](configure_with_settings_file.md) - Used for configuring multiple RTK devices identically
- [Display](configure_from_display.md) - Switch modes from the device's own buttons
- [Ethernet](configure_with_ethernet.md) - RTK EVK only

The GNSS receiver inside some products can also be configured directly with the manufacturer's tools: [RxTools](configure_with_rxtools.md) or [Ethernet over USB](configure_with_ethernet_over_usb.md) on the RTK Facet mosaic, and [u-center](configure_with_ucenter.md) on the RTK EVK. The firmware configures the receiver at power on, so changes made this way can be overwritten.

The [Bluetooth or Serial Terminal](serial_menu_overview.md) methods are recommended for most advanced configurations. Most, but not all settings are also available over WiFi but can be tricky to input via mobile phone.

If you have a question about using your RTK product, post it on the [SparkFun Community forum](https://community.sparkfun.com/c/global-positioning-system-gps/enclosed-products/118). For a bug report or feature request about the RTK firmware specifically, open an issue on the [firmware's repository](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues). If you feel like bragging or showing off what you did with your RTK product, we'd be thrilled to hear about it on the forum as well!

Topics like how to attach an antenna or other hardware-specific topics are best read on the Hookup Guides for the individual products.
