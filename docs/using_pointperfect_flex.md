# Using PointPerfect Flex

u-blox has permanently ended the PointPerfect Flex correction services: Flex over NTRIP (RTCM) and Flex over MQTT (IP/SPARTN, including the older "IP" plans). RTK Everywhere Firmware v3.6 and later removes support for these services. PointPerfect corrections are not currently offered through the RTK Everywhere Firmware.

When a unit that was set to PointPerfect Flex NTRIP/RTCM or Flex MQTT is updated to v3.6 or later, the PointPerfect service is changed to Disabled at boot and a message is printed over serial. If the Flex NTRIP/RTCM service had loaded the u-blox caster (ppntrip.services.u-blox.com) into the NTRIP Client, the NTRIP Client is turned off. The caster settings are left in place so they can be viewed and replaced with the details of another caster.

To continue getting RTK corrections, consider one of these alternatives:

- An NTRIP Caster from a commercial, public, or civilian provider. See [Correction Sources](correction_sources.md) for a list of providers. Corrections can be obtained using the NTRIP Client within your GIS app (see [GIS Software](gis_software_android.md)) or the [NTRIP Client](menu_gnss.md#ntrip-client) built into the RTK device.
- A local base station. See [Creating a Local Base](local_base.md).
- PPP corrections, on platforms that support them. See [Galileo HAS](correction_sources.md#galileo-has).
