# Using PointPerfect Flex

PointPerfect Flex is a correction service from u-blox, delivered over NTRIP. It works with every RTK Everywhere device.

1. Purchase a [PointPerfect monthly subscription](https://www.sparkpnt.com/products/pointperfect).
2. You will receive an email with your NTRIP credentials: the caster address, port, mount point, username and password.
3. Enter those credentials into the NTRIP Client of your GIS app (see [GIS Software](gis_software_android.md)), or into the [NTRIP Client](menu_gnss.md#ntrip-client) built into the RTK device.

Once corrections are flowing, the device will reach RTK Float and then RTK Fix. PointPerfect is a State Space Representation (SSR) service, so convergence takes longer than with a local base or a classic reference network; see [OSR vs SSR](correction_sources.md#osr-vs-ssr). Coverage is shown on the [PointPerfect coverage map](https://www.u-blox.com/en/pointperfect-service-coverage).

Other ways to get RTK corrections:

- An NTRIP Caster from a commercial, public, or civilian provider. See [Correction Sources](correction_sources.md) for a list of providers.
- A local base station. See [Creating a Local Base](local_base.md).
- PPP corrections, on platforms that support them. See [Galileo HAS](correction_sources.md#galileo-has).
