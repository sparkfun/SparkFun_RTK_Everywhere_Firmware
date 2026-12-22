/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
Begin.ino

  This module implements the initial startup functions for GNSS, SD, display,
  radio, etc.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#include <esp_mac.h> // required - exposes esp_mac_type_t values

//----------------------------------------
// Constants
//----------------------------------------

#define MAX_ADC_VOLTAGE 3300 // Millivolts

//----------------------------------------
// Locals
//----------------------------------------

static uint32_t i2cPowerUpDelay;

//=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
// Hardware initialization functions
//=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

//----------------------------------------
// Compute the upper and lower threshold values
//----------------------------------------
float computeThreshold(float r1, float r2, float tolerance)
{
    return MAX_ADC_VOLTAGE * (r2 * (1.0 + (tolerance / 100.0))) /
           ((r1 * (1.0 + (-tolerance / 100.0))) + (r2 * (1.0 + (tolerance / 100.0))));
}

//----------------------------------------
// Determine if the measured value matches the product ID value
// idWithAdc applies resistor tolerance using worst-case tolerances:
// Upper threshold: R1 down by TOLERANCE, R2 up by TOLERANCE
// Lower threshold: R1 up by TOLERANCE, R2 down by TOLERANCE
// Testing shows the combined ADC+resistors is under a 1% window
// But the internal ESP32 VRef fuse is not always set correctly
//----------------------------------------
bool idWithAdc(uint16_t mvMeasured, float r1, float r2, float tolerance)
{
    float lowerThreshold;
    float upperThreshold;

    //                                ADC input
    //                       r1 KOhms     |     r2 KOhms
    //  MAX_ADC_VOLTAGE -----/\/\/\/\-----+-----/\/\/\/\----- Ground

    // Return true if the mvMeasured value is within the tolerance range
    // of the mvProduct value
    upperThreshold = ceil(computeThreshold(r1, r2, tolerance));
    lowerThreshold = floor(computeThreshold(r1, r2, -tolerance));

    bool result = (upperThreshold > mvMeasured) && (mvMeasured > lowerThreshold);
    if (result && ENABLE_DEVELOPER)
        systemPrintf("R1: %0.2f R2: %0.2f lowerThreshold: %0.0f mvMeasured: %d upperThreshold: %0.0f\r\n", r1, r2,
                     lowerThreshold, mvMeasured, upperThreshold);

    return result;
}

//----------------------------------------
// Read the voltage on the device ID pin to determine the product
//----------------------------------------
uint16_t readBoardIdValue()
{
    // Use ADC to check the resistor divider
    int pin_deviceID = 35;
    uint16_t idValue = analogReadMilliVolts(pin_deviceID);
    idValue = analogReadMilliVolts(pin_deviceID); // Read twice - just in case
    return idValue;
}

//----------------------------------------
// Use a pair of resistors on pin 35 to ID the board type
// If the ID resistors are not available then use a variety of other methods
// (I2C, GPIO test, etc) to ID the board.
// Assume no hardware interfaces have been started so we need to start/stop any hardware
// used in tests accordingly.
//----------------------------------------
void identifyBoard()
{
    uint16_t idValue = 0;
    char line[128];
    const productProperties * prop;

#if ENABLE_DEVELOPER && defined(DEVELOPER_MAC_ADDRESS)
    static const uint8_t developerMacAddress[] = {DEVELOPER_MAC_ADDRESS};
    esp_base_mac_addr_set(developerMacAddress);
    systemPrintln("\r\nWARNING! The ESP32 Base MAC Address has been overwritten with DEVELOPER_MAC_ADDRESS\r\n");
#endif

    // Get unit MAC address
    // This was in beginVersion, but is needed earlier so that beginBoard
    // can print the MAC address if identifyBoard fails.
    getMacAddresses(wifiMACAddress, "wifiMACAddress", ESP_MAC_WIFI_STA, true);
    getMacAddresses(btMACAddress, "btMACAddress", ESP_MAC_BT, true);
    getMacAddresses(ethernetMACAddress, "ethernetMACAddress", ESP_MAC_ETH, true);

    // First, test for devices that do not have ID resistors
    if (productVariant == RTK_UNKNOWN)
    {
        testI2cDevices();
    }

    if (productVariant == RTK_UNKNOWN)
    {
        // Use ADC to check the resistor divider
        idValue = readBoardIdValue();

        // Lookup the product ID
        prop = getProductPropertiesFromAdcValue(idValue);
        if (prop)
            productVariant = prop->productVariant;
    }

    // Lookup the product properties
    String productNameString = buildBaseProductName(productVariant);
    const char * productName = productNameString.c_str();

    // Display the product
    if (idValue)
        snprintf(line, sizeof(line), "%s (ADC ID %d mV)", productName, idValue);
    else
        snprintf(line, sizeof(line), "%s", productName);
    for (int i = 0; i < strlen(line); i++)
        systemPrint("=");
    systemPrintln();
    systemPrintln(line);
    for (int i = 0; i < strlen(line); i++)
        systemPrint("=");
    systemPrintln();
}

//----------------------------------------
// Turn on power for the display before beginDisplay
//----------------------------------------
void peripheralsOn()
{
    if (present.peripheralPowerControl)
    {
        digitalWrite(pin_peripheralPowerControl, HIGH);
        i2cPowerUpDelay = millis() + 860; // Allow devices on I2C bus to stabilize before I2C communication begins

        if (ENABLE_DEVELOPER)
            i2cPowerUpDelay = millis(); // Skip startup time
    }
}

//----------------------------------------
// Turn off power to the display
//----------------------------------------
void peripheralsOff()
{
    if (present.peripheralPowerControl)
    {
        digitalWrite(pin_peripheralPowerControl, LOW);
    }
}

//----------------------------------------
// Assign pin numbers and initial pin states
// Generally speaking, digitalWrites should be done in separate functions,
// and this is the only function where pinModes are set
//----------------------------------------
void beginBoard()
{
    if (productVariant == RTK_UNKNOWN)
    {
        // RTK is unknown. We can not proceed...
        // We don't know the productVariant, but we do know the MAC address. Print that.
        char hardwareID[30];
        snprintf(hardwareID, sizeof(hardwareID), "Device MAC: %02X%02X%02X%02X%02X%02X", btMACAddress[0],
                 btMACAddress[1], btMACAddress[2], btMACAddress[3], btMACAddress[4], btMACAddress[5]);
        systemPrintln("========================");
        systemPrintln(hardwareID);
        systemPrintln("========================");

        reportFatalError("Product variant unknown. Unable to proceed. Please contact SparkFun with the \"Device MAC\" "
                         "and the \"Board ADC ID (mV)\" reported above.");
    }
    else if (productVariant == RTK_TORCH)
    {
        // Specify the GNSS radio
#ifdef COMPILE_UM980
        gnss = (GNSS *)new GNSS_UM980();
#else  // COMPILE_UM980
        gnss = (GNSS *)new GNSS_None();
        systemPrintln("<<<<<<<<<< !!!!!!!!!! UM980 NOT COMPILED !!!!!!!!!! >>>>>>>>>>");
#endif // COMPILE_UM980

        present.psram_2mb = true;
        present.gnss_um980 = true;
        present.radio_lora = true;
        present.fuelgauge_bq40z50 = true;
        present.charger_mp2762a = true;
        present.encryption_atecc608a = true;
        present.button_powerHigh = true; // Button is pressed when high
        present.beeper = true;
        present.gnss_to_uart = true;
        present.pppCapable = true;
        present.multipathMitigation = true; // UM980 has MPM, other platforms do not
        present.minCN0 = true;
        present.minElevation = true;
        present.dynamicModel = true;
        present.display_type = DISPLAY_MAX_NONE;
        present.rtcm1033AntennaDescription = true;

#ifdef COMPILE_IM19_IMU
        present.imu_im19 = true; // Allow tiltUpdate() to run
#endif                           // COMPILE_IM19_IMU
        pin_I2C0_SDA = 15;
        pin_I2C0_SCL = 4;

        pin_GnssUart_RX = 26;
        pin_GnssUart_TX = 27;
        pin_GNSS_DR_Reset = 22; // Push low to reset GNSS/DR.

        pin_powerButton = 34;

        pin_IMU_RX = 14; // Pin 16 is not available on Torch due to PSRAM
        pin_IMU_TX = 17;
        pin_IMU_Boot = 2; // On Torch ESP GPIO2 is connected to DR_BOOT of the IM19.

        pin_GNSS_TimePulse = 39; // PPS on UM980

        pin_muxA = 18; // Controls U12 switch between ESP UART1 to UM980 UART3 or LoRa UART0
        pin_muxB = 12; // Controls U18 switch between ESP UART0 to LoRa UART2 or UM980 UART1
        pin_usbSelect = 21;
        pin_powerAdapterDetect = 36; // Goes low when USB cable is plugged in

        pin_batteryStatusLED = 0;
        pin_bluetoothStatusLED = 32;
        pin_gnssStatusLED = 13;

        pin_beeper = 33;

        pin_loraRadio_power = 19; // LoRa_EN
        pin_loraRadio_boot = 23;  // LoRa_BOOT0
        pin_loraRadio_reset = 5;  // LoRa_NRST

        DMW_if systemPrintf("pin_bluetoothStatusLED: %d\r\n", pin_bluetoothStatusLED);
        pinMode(pin_bluetoothStatusLED, OUTPUT);

        DMW_if systemPrintf("pin_gnssStatusLED: %d\r\n", pin_gnssStatusLED);
        pinMode(pin_gnssStatusLED, OUTPUT);

        DMW_if systemPrintf("pin_batteryStatusLED: %d\r\n", pin_batteryStatusLED);
        pinMode(pin_batteryStatusLED, OUTPUT);

        // Turn on Bluetooth, GNSS, and Battery LEDs to indicate power on
        bluetoothLedOn();
        gnssStatusLedOn();
        batteryStatusLedOn();

        pinMode(pin_beeper, OUTPUT);
        beepOff();

        pinMode(pin_powerButton, INPUT);

        pinMode(pin_GNSS_TimePulse, INPUT);

        pinMode(pin_GNSS_DR_Reset, OUTPUT);
        gpioGnssBoot(); // Tell UM980 and IMU to boot

        pinMode(pin_powerAdapterDetect, INPUT); // Has 10k pullup

        pinMode(pin_usbSelect, OUTPUT);
        digitalWrite(pin_usbSelect, HIGH); // Keep CH340 connected to USB bus

        pinMode(pin_muxA, OUTPUT);
        muxSelectUm980(); // Connect ESP UART1 to UM980

        pinMode(pin_muxB, OUTPUT);
        muxSelectUsb(); // On Torch: connect ESP UART0 to CH340 Serial

        settings.dataPortBaud = 115200; // Override settings. Use UM980 at 115200bps.

        pinMode(pin_loraRadio_power, OUTPUT);
        gpioLoraPowerOff(); // Keep LoRa powered down for now

        pinMode(pin_loraRadio_boot, OUTPUT);
        digitalWrite(pin_loraRadio_boot, LOW); // Exit bootloader, run program

        pinMode(pin_loraRadio_reset, OUTPUT);
        digitalWrite(pin_loraRadio_reset, LOW); // Reset STM32/radio
    }

    else if (productVariant == RTK_EVK)
    {
        // Specify the GNSS radio
#ifdef COMPILE_ZED
        gnss = (GNSS *)new GNSS_ZED();
#else  // COMPILE_ZED
        gnss = (GNSS *)new GNSS_None();
        systemPrintln("<<<<<<<<<< !!!!!!!!!! ZED NOT COMPILED !!!!!!!!!! >>>>>>>>>>");
#endif // COMPILE_ZED

        // Pin defs etc. for EVK v1.1
        present.psram_4mb = true;
        present.gnss_zedf9p = true;
        present.cellular_lara = true;
        present.ethernet_ws5500 = true;
        present.microSd = true;
        present.microSdCardDetectLow = true;
        present.button_mode = true;
        // Peripheral power controls the OLED, SD, ZED, NEO, USB Hub, LARA - if the SPWR & TPWR jumpers have been
        // changed
        present.peripheralPowerControl = true;
        present.laraPowerControl = true; // Tertiary power controls the LARA
        present.antennaShortOpen = true;
        present.timePulseInterrupt = true;
        present.gnss_to_uart = true;
        present.i2c0BusSpeed_400 = true; // Run bus at higher speed
        present.i2c1 = true;
        present.display_i2c1 = true;
        present.display_type = DISPLAY_128x64;
        present.i2c1BusSpeed_400 = true; // Run display bus at higher speed
        present.minCN0 = true;
        present.minElevation = true;
        present.dynamicModel = true;

        // Pin Allocations:
        // 35, D1  : Serial TX (CH340 RX)
        // 34, D3  : Serial RX (CH340 TX)

        // 25, D0  : Boot + Boot Button
        pin_modeButton = 0;
        // 24, D2  : Status LED
        pin_baseStatusLED = 2;
        // pin_debug = 2; // On EVK we can use the Status LED for debug
        //  29, D5  : GNSS TP via 74LVC4066 switch
        pin_GNSS_TimePulse = 5;
        // 14, D12 : I2C1 SDA via 74LVC4066 switch
        pin_I2C1_SDA = 12;
        // 23, D15 : I2C1 SCL via 74LVC4066 switch
        pin_I2C1_SCL = 15;

        // 26, D4  : microSD card select bar
        pin_microSD_CS = 4;
        // 16, D13 : LARA_TXDI
        pin_Cellular_TX = 13;
        // 13, D14 : LARA_RXDO
        pin_Cellular_RX = 14;

        // 30, D18 : SPI SCK --> Ethernet, microSD card
        // 31, D19 : SPI POCI --> microSD card SDO
        // 33, D21 : I2C0 SDA --> ZED, NEO, USB2514B, TP, I/O connector
        pin_I2C0_SDA = 21;
        // 36, D22 : I2C0 SCL
        pin_I2C0_SCL = 22;
        // 37, D23 : SPI PICO --> microSD card SDI
        // 10, D25 : GNSS RX --> ZED UART1 TXO
        pin_GnssUart_RX = 25;
        // 11, D26 : LARA_PWR_ON
        pin_Cellular_PWR_ON = 26;
        pin_Cellular_Reset = pin_Cellular_PWR_ON;
        cellularModemResetLow = false;
        laraPwrLowValue = 1;

        // 12, D27 : Ethernet Chip Select
        pin_Ethernet_CS = 27;
        //  8, D32 : PWREN
        pin_peripheralPowerControl = 32;
        //  9, D33 : GNSS TX --> ZED UART1 RXI
        pin_GnssUart_TX = 33;
        //  6, A34 : LARA_NI
        pin_Cellular_Network_Indicator = 34;
        //  7, A35 : Board Detect (1.1V)
        //  4, A36 : microSD card detect
        pin_microSD_CardDetect = 36;
        //  5, A39 : Ethernet Interrupt
        pin_Ethernet_Interrupt = 39;

        pin_PICO = 23; // SPI PICO --> microSD card SDI
        pin_POCI = 19; // SPI POCI --> microSD card SDO
        pin_SCK = 18;

        // Disable the Ethernet controller
        DMW_if systemPrintf("pin_Ethernet_CS: %d\r\n", pin_Ethernet_CS);
        pinMode(pin_Ethernet_CS, OUTPUT);
        digitalWrite(pin_Ethernet_CS, HIGH);

        DMW_if systemPrintf("pin_microSD_CardDetect: %d\r\n", pin_microSD_CardDetect);
        pinMode(pin_microSD_CardDetect, INPUT); // Internal pullups not supported on input only pins

        // Disable the microSD card
        DMW_if systemPrintf("pin_microSD_CS: %d\r\n", pin_microSD_CS);
        pinMode(pin_microSD_CS, OUTPUT);
        gpioSdDeselectCard();

        DMW_if systemPrintf("pin_baseStatusLED: %d\r\n", pin_baseStatusLED);
        pinMode(pin_baseStatusLED, OUTPUT);
        baseStatusLedOff();

        DMW_if systemPrintf("pin_debug: %d\r\n", pin_debug);
        pinMode(pin_debug, OUTPUT);
        pinDebugOff();

        DMW_if systemPrintf("pin_Cellular_Network_Indicator: %d\r\n", pin_Cellular_Network_Indicator);
        pinMode(pin_Cellular_Network_Indicator, INPUT);

        // In the fullness of time, pin_Cellular_PWR_ON will (probably) be controlled by the Cellular Library
        DMW_if systemPrintf("pin_Cellular_PWR_ON: %d\r\n", pin_Cellular_PWR_ON);
        pinMode(pin_Cellular_PWR_ON, OUTPUT);
        digitalWrite(pin_Cellular_PWR_ON, LOW);

        // Turn on power to the peripherals
        DMW_if systemPrintf("pin_peripheralPowerControl: %d\r\n", pin_peripheralPowerControl);
        pinMode(pin_peripheralPowerControl, OUTPUT);
        peripheralsOn(); // Turn on power to OLED, SD, ZED, NEO, USB Hub, LARA - if SPWR & TPWR jumpers have been
                         // changed
    }

    else if (productVariant == RTK_FACET_MOSAIC) // RTK_FACET_MOSAIC V1.2
    {
        // How it works:
        // The mosaic COM ports COM1 and COM4 are connected to the ESP32
        // To keep things ~similar to the Torch and the original Facet:
        //   COM1 TX will output RTCM and NMEA at programmable rates, plus SBF PVTGeodetic, ReceiverTime and GPGST
        //   The RTCM and NMEA will be encapsulated in SBF format - this makes it easier to parse
        //   COM1 RX carries RTCM messages from NTRIP to the mosaic
        //   COM4 is used to configure the mosaic using CMD Command Line commands
        //   COM4 TX only carries plain text Command Replies
        // mosaic COM2 is connected to the Radio connector
        // mosaic COM2 will output NMEA and/or RTCM (unencapsulated) at the same rate as COM1
        // mosaic COM2 input is "auto" - it will accept RTCMv3 corrections
        // mosaic COM3 is connected to the Data connector - via the multiplexer
        // mosaic COM3 is available as a generic COM port. The firmware configures the baud. Nothing else.

        // NOTE: Facet FP with mosaic-X5 is VERY different!

        // Specify the GNSS radio
#ifdef COMPILE_MOSAICX5
        gnss = (GNSS *)new GNSS_MOSAIC();
#else  // COMPILE_MOSAICX5
        gnss = (GNSS *)new GNSS_None();
        systemPrintln("<<<<<<<<<< !!!!!!!!!! MOSAICX5 NOT COMPILED !!!!!!!!!! >>>>>>>>>>");
#endif // COMPILE_MOSAICX5

        present.psram_4mb = true;
        present.gnss_mosaicX5 = true;
        present.display_i2c0 = true;
        present.display_type = DISPLAY_64x48;
        present.i2c0BusSpeed_400 = true;
        present.peripheralPowerControl = true;
        present.button_powerLow = true; // Button is pressed when low
        present.charger_mcp73833 = true;
        present.fuelgauge_max17048 = true;
        present.portDataMux = true;
        present.fastPowerOff = true;
        present.invertedFastPowerOff = true;
        present.gnss_to_uart = true;
        present.gnss_to_uart2 = true;
        present.mosaicMicroSd = true;
        present.microSdCardDetectLow = true; // Except microSD is connected to mosaic... present.microSd is false

        present.minCN0 = true;
        present.minElevation = true;
        present.dynamicModel = true;
        present.rtcm1033AntennaDescription = true;

        pin_muxA = 2;
        pin_muxB = 12;
        pin_GnssUart2_RX = 4;
        pin_GnssUart_RX = 13;
        pin_GnssUart_TX = 14;
        pin_microSD_CardDetect = 15; // Except microSD is connected to mosaic... present.microSd is false
        pin_GnssEvent = 18;
        pin_chargerLED2 = 19;
        pin_I2C0_SDA = 21;
        pin_I2C0_SCL = 22;
        pin_GnssOnOff = 23;
        pin_GnssUart2_TX = 25;
        pin_muxDAC = 26;
        pin_peripheralPowerControl = 27;
        pin_powerButton = 32;
        pin_powerFastOff = 33;
        pin_chargerLED = 34;
        pin_GnssReady = 36;
        pin_muxADC = 39;

        pinMode(pin_muxA, OUTPUT);
        pinMode(pin_muxB, OUTPUT);

        pinMode(pin_powerFastOff, INPUT); // Soft power switch has 10k pull-down

        // Charger Status STAT1 (pin_chargerLED) and STAT2 (pin_chargerLED2) have pull-ups to 3.3V
        // Charger Status STAT1 is interfaced via a diode and requires ADC. LOW will not be 0V.
        pinMode(pin_chargerLED, INPUT);
        pinMode(pin_chargerLED2, INPUT);

        // Turn on power to the mosaic and OLED
        DMW_if systemPrintf("pin_peripheralPowerControl: %d\r\n", pin_peripheralPowerControl);
        pinMode(pin_peripheralPowerControl, OUTPUT);
        peripheralsOn(); // Turn on power to OLED, SD, mosaic

        DMW_if systemPrintf("pin_microSD_CardDetect: %d\r\n", pin_microSD_CardDetect);
        pinMode(pin_microSD_CardDetect, INPUT_PULLUP);
    }

    else if (productVariant == RTK_POSTCARD)
    {
        // Specify the GNSS radio
#ifdef COMPILE_LG290P
        gnss = (GNSS *)new GNSS_LG290P();
#else  // COMPILE_LGP290P
        gnss = (GNSS *)new GNSS_None();
        systemPrintln("<<<<<<<<<< !!!!!!!!!! LG290P NOT COMPILED !!!!!!!!!! >>>>>>>>>>");
#endif // COMPILE_LGP290P

        present.psram_2mb = true;
        present.gnss_lg290p = true;
        present.gnss_to_uart = true;
        present.gnssUpdatePort = "CH342 Channel B";

        // The following are present on the optional shield. Devices will be marked offline if shield is not present.
        present.charger_mcp73833 = true;
        present.fuelgauge_max17048 = true;
        present.display_i2c0 = true;
        present.i2c0BusSpeed_400 = true; // Run display bus at higher speed
        present.i2c1 = true;             // Qwiic bus
        present.display_type = DISPLAY_128x64;
        present.microSd = true;
        present.gpioExpanderButtons = true;
        present.microSdCardDetectGpioExpanderHigh = true; // CD is on GPIO 5 of expander. High = SD in place.

        // We can't enable here because we don't know if lg290pFirmwareVersion is >= v1.5
        // present.minElevation = true;
        // present.minCN0 = true;
        // present.rtcm1033AntennaDescription = true; // Added at protocol 1.1

        pin_I2C0_SDA = 7;
        pin_I2C0_SCL = 20;

        pin_I2C1_SDA = 13;
        pin_I2C1_SCL = 19;

        pin_GnssUart_RX = 21;
        pin_GnssUart_TX = 22;

        pin_GNSS_Reset = 33;
        pin_GNSS_TimePulse = 36; // PPS on LG290P

        pin_PICO = 26; // SPI PICO --> microSD card SDI
        pin_POCI = 25; // SPI POCI --> microSD card SDO
        pin_SCK = 32;
        pin_microSD_CS = 27;

        pin_gpioExpanderInterrupt = 14; // Pin 'AOI' (Analog Output Input) on Portability Shield

        pin_bluetoothStatusLED = 4; // Blue LED
        pin_gnssStatusLED = 0;      // Green LED

        // Turn on Bluetooth and GNSS LEDs to indicate power on
        pinMode(pin_bluetoothStatusLED, OUTPUT);
        bluetoothLedOn();
        pinMode(pin_gnssStatusLED, OUTPUT);
        gnssStatusLedOn();

        pinMode(pin_GNSS_TimePulse, INPUT);

        pinMode(pin_GNSS_Reset, OUTPUT);
        gpioGnssBoot(); // Tell LG290P to boot

        // Disable the microSD card
        pinMode(pin_microSD_CS, OUTPUT);
        gpioSdDeselectCard();
    }

    else if (productVariant == RTK_FACET_FP)
    {
        present.psram_2mb = true;

        present.fuelgauge_bq40z50 = true;

        present.radio_lora = true;
        present.loraDedicatedUart = true; // Direct connection from GNSS UART2 to LoRa UART0

        present.button_powerLow = true; // Button is pressed when low
        present.button_function = true; // Function or Fn button. Low when pressed
        present.beeper = true;
        present.gnss_to_uart = true;

        present.gpioExpanderSwitches = true;
        present.microSd = true;
        present.microSdCardDetectLow = true;

        present.display_i2c0 = true;
        // present.i2c0BusSpeed_400 = true; // The BQ40Z50 fuel gauge requires 100kHz
        present.display_type = DISPLAY_128x64; // Standard Facet FP OLED. Changed to DISPLAY_184x88 by i2cBusInitialization if needed
        present.displayInverted = true;

        present.fastPowerOff = true;
        present.invertedFastPowerOff = true; // Drive POWER_KILL high to cause powerdown

        // Direct connection for gnssFirmwareDirectConnectHardware()
        present.gnssUpdatePort = "CH342 Channel A";

        pin_I2C0_SDA = 15;
        pin_I2C0_SCL = 4;

        pin_GnssUart_RX = 26;
        pin_GnssUart_TX = 27;

        pin_powerButton = 34;
        pin_powerFastOff = 23;
        pin_modeButton = 25;

        pin_IMU_RX = 14; // ESP32 UART2, also connected to LoRa radio through SW3
        pin_IMU_TX = 17;

        // CHARGE_STATUS_OUT: MP2672A STAT. Low while charging, toggles on a charger fault.
        // See chargerStatUpdate()
        pin_powerAdapterDetect = 36;

        pin_bluetoothStatusLED = 32;

        pin_beeper = 33;

        pin_PICO = 21; // SPI PICO --> microSD card SDI
        pin_POCI = 19; // SPI POCI --> microSD card SDO
        pin_SCK = 18;  // SPI SCK --> microSD card SCK
        pin_microSD_CS = 22;
        pin_microSD_CardDetect = 39;

        // LoRa pins are connected to GPIO expander
        // LoRa_EN connected to Expander IO4 powers the LoRa module when high
        // LoRa_BOOT0 connected to Expander IO6 enters bootloader mode when high
        // The LoRa interface is connected to ESP32 UART2

        pinMode(pin_powerFastOff, OUTPUT);
        digitalWrite(pin_powerFastOff, LOW); // Low = Stay on. High = turn off.

        DMW_if systemPrintf("pin_bluetoothStatusLED: %d\r\n", pin_bluetoothStatusLED);
        pinMode(pin_bluetoothStatusLED, OUTPUT);

        pinMode(pin_microSD_CardDetect, INPUT_PULLUP);

        // Disable the microSD card
        pinMode(pin_microSD_CS, OUTPUT);
        gpioSdDeselectCard();

        // Turn on Bluetooth LED to indicate power on
        bluetoothLedOn();

        pinMode(pin_beeper, OUTPUT);
        beepOff();

        pinMode(pin_powerButton, INPUT);

        pinMode(pin_powerAdapterDetect, INPUT); // Has 10k pullup

        // We don't disable peripherals (aka set pins on the GPIO expander) here because I2C has not yet been started

        // GNSS receiver type is determined later in gnssDetectReceiverType()
    }

    else if (productVariant == RTK_TORCH_X2)
    {
        // Specify the GNSS radio
#ifdef COMPILE_LG290P
        gnss = (GNSS *)new GNSS_LG290P();
#else  // COMPILE_UM980
        gnss = (GNSS *)new GNSS_None();
        systemPrintln("<<<<<<<<<< !!!!!!!!!! LG290P NOT COMPILED !!!!!!!!!! >>>>>>>>>>");
#endif // COMPILE_UM980

        present.psram_2mb = true;
        present.gnss_lg290p = true;
        present.fuelgauge_bq40z50 = true;
        present.button_powerLow = true; // Button is pressed when low
        present.beeper = true;
        present.gnss_to_uart = true;
        present.fastPowerOff = true;
        present.invertedFastPowerOff = true; // Drive PWRKILL high to cause powerdown
        present.gnssUpdatePort = "CH342 Channel A";

        // We can't enable GNSS features here because we don't know if lg290pFirmwareVersion is >= v1.5
        // present.minElevation = true;
        // present.minCN0 = true;
        // present.rtcm1033AntennaDescription = true; // Added at protocol 1.1

        pin_I2C0_SDA = 15;
        pin_I2C0_SCL = 4;

        pin_GnssUart_RX = 14; // Torch X2 uses UART2 of ESP32 to communicate with LG290P
        pin_GnssUart_TX = 17;
        pin_GNSS_DR_Reset = 22; // Push low to reset GNSS/DR.

        pin_GNSS_TimePulse = 39; // PPS on LG290P

        pin_usbSelect = 12;          // Controls U18 switch between ESP UART0 to USB or GNSS UART1
        pin_powerAdapterDetect = 36; // Goes low when USB cable is plugged in

        pin_batteryStatusLED = 0;
        pin_bluetoothStatusLED = 32;
        pin_gnssStatusLED = 13;

        pin_beeper = 33;

        pin_powerButton = 34;
        pin_powerFastOff = 18; // PWRKILL

        pin_loraRadio_power = 19; // LoRa_EN
        // pin_loraRadio_boot = 23;  // LoRa_BOOT0
        // pin_loraRadio_reset = 5;  // LoRa_NRST

        pinMode(pin_powerFastOff, INPUT); // Leave this as an input. powerDown() will drive high for fast power off

        DMW_if systemPrintf("pin_bluetoothStatusLED: %d\r\n", pin_bluetoothStatusLED);
        pinMode(pin_bluetoothStatusLED, OUTPUT);

        DMW_if systemPrintf("pin_gnssStatusLED: %d\r\n", pin_gnssStatusLED);
        pinMode(pin_gnssStatusLED, OUTPUT);

        DMW_if systemPrintf("pin_batteryStatusLED: %d\r\n", pin_batteryStatusLED);
        pinMode(pin_batteryStatusLED, OUTPUT);

        // Turn on Bluetooth, GNSS, and Battery LEDs to indicate power on
        bluetoothLedOn();
        gnssStatusLedOn();
        batteryStatusLedOn();

        pinMode(pin_beeper, OUTPUT);
        beepOff();

        pinMode(pin_powerButton, INPUT);

        pinMode(pin_GNSS_TimePulse, INPUT);

        pinMode(pin_GNSS_DR_Reset, OUTPUT);
        gpioGnssBoot(); // Tell GNSS to boot

        pinMode(pin_powerAdapterDetect, INPUT); // Has 10k pullup

        pinMode(pin_usbSelect, OUTPUT);
        digitalWrite(pin_usbSelect, LOW); // Keep ESP32 connected to CH342 (not GNSS UART1)

        // LoRa not mounted in X2, but power down to be sure
        pinMode(pin_loraRadio_power, OUTPUT);
        gpioLoraPowerOff(); // Keep LoRa powered down for now
    }
}

//----------------------------------------
//----------------------------------------
void beginVersion()
{
    espFirmwareVersionGet(deviceFirmware, sizeof(deviceFirmware), false);

    char versionString[21];
    espFirmwareVersionGet(versionString, sizeof(versionString), true);

    // The GNSS and Tilt could be unknown. Show the generic name only
    String productNameString = buildBaseProductName(productVariant);
    const char * title = productNameString.c_str();
    for (int i = 0; i < strlen(title); i++)
        systemPrint("=");
    systemPrintln();
    systemPrintln(title);
    for (int i = 0; i < strlen(title); i++)
        systemPrint("=");
    systemPrintln();

    // For all boards, check reset reason. If reset was due to wdt or panic, append the last log
    loadSettingsPartial(); // Loads settings from LFS
    if ((esp_reset_reason() == ESP_RST_POWERON) || (esp_reset_reason() == ESP_RST_SW))
    {
        reuseLastLog = false; // Start new log

        if (settings.enableResetDisplay == true)
        {
            settings.resetCount = 0;
            recordSystemSettingsToFileLFS(settingsFileName); // Avoid overwriting LittleFS settings onto SD
        }
        settings.resetCount = 0;
    }
    else
    {
        reuseLastLog = true; // Attempt to reuse previous log

        if (settings.enableResetDisplay == true)
        {
            settings.resetCount++;
            systemPrintf("resetCount: %d\r\n", settings.resetCount);
            recordSystemSettingsToFileLFS(settingsFileName); // Avoid overwriting LittleFS settings onto SD
        }

        systemPrint("Reset reason: ");
        switch (esp_reset_reason())
        {
        case ESP_RST_UNKNOWN:
            systemPrintln("ESP_RST_UNKNOWN");
            break;
        case ESP_RST_POWERON:
            systemPrintln("ESP_RST_POWERON");
            break;
        case ESP_RST_SW:
            systemPrintln("ESP_RST_SW");
            break;
        case ESP_RST_PANIC:
            systemPrintln("ESP_RST_PANIC");
            break;
        case ESP_RST_INT_WDT:
            systemPrintln("ESP_RST_INT_WDT");
            break;
        case ESP_RST_TASK_WDT:
            systemPrintln("ESP_RST_TASK_WDT");
            break;
        case ESP_RST_WDT:
            systemPrintln("ESP_RST_WDT");
            break;
        case ESP_RST_DEEPSLEEP:
            systemPrintln("ESP_RST_DEEPSLEEP");
            break;
        case ESP_RST_BROWNOUT:
            systemPrintln("ESP_RST_BROWNOUT");
            break;
        case ESP_RST_SDIO:
            systemPrintln("ESP_RST_SDIO");
            break;
        default:
            systemPrintln("Unknown");
        }
    }
}

//----------------------------------------
// Initialize the SPI controller
//----------------------------------------
void beginSPI(bool force) // Call after beginBoard
{
    static bool started = false;

    bool spiNeeded = present.ethernet_ws5500 || present.microSd;

    if (force || (spiNeeded && !started))
    {
        SPI.begin(pin_SCK, pin_POCI, pin_PICO);
        started = true;
    }
}

//----------------------------------------
// Initialize the SD layer on top of the SPI controller
//----------------------------------------
void beginSD()
{
    if (present.microSd == false)
        return;

    bool gotSemaphore;

    gotSemaphore = false;

    while (settings.enableSD == true) // Note: settings.enableSD is never set to false
    {
        // Setup SD card access semaphore
        if (sdCardSemaphore == nullptr)
        {
            sdCardSemaphore = xSemaphoreCreateMutex();
            if (sdCardSemaphore == nullptr)
            {
                systemPrintln("ERROR: Failed to create sdCardSemaphore");
                break;
            }
        }
        else if (xSemaphoreTake(sdCardSemaphore, fatSemaphore_shortWait_ms) != pdPASS)
        {
            // This is OK since a retry will occur next loop
            log_d("sdCardSemaphore failed to yield, Begin.ino line %d", __LINE__);
            break;
        }
        gotSemaphore = true;
        markSemaphore(FUNCTION_BEGINSD);

        // Check to see if a card is present
        if (sdCardPresent() == false)
            break; // Give up on loop

        // If an SD card is present, allow SdFat to take over
        systemPrintf("SD card detected @ %s\r\n", getTimeStamp());

        // Allocate the data structure that manages the microSD card
        if (!sd)
        {
            sd = new SdFat();
            if (!sd)
            {
                log_d("Failed to allocate the SdFat structure!");
                break;
            }
        }

        if (settings.spiFrequency > 16)
        {
            systemPrintln("Error: SPI Frequency out of range. Default to 16MHz");
            settings.spiFrequency = 16;
        }

        if (sd->begin(SdSpiConfig(pin_microSD_CS, SHARED_SPI, SD_SCK_MHZ(settings.spiFrequency))) == false)
        {
            int tries = 0;
            int maxTries = 1;
            for (; tries < maxTries; tries++)
            {
                // systemPrintf("SD init failed - using SPI and SdFat. Trying again %d out of %d\r\n", tries + 1,
                // maxTries);

                delay(250); // Give SD more time to power up, then try again
                if (sd->begin(SdSpiConfig(pin_microSD_CS, SHARED_SPI, SD_SCK_MHZ(settings.spiFrequency))) == true)
                    break;
            }

            if (tries == maxTries)
            {
                systemPrintln("microSD init failed. Is card formatted? Marking card offline.");
                gpioSdDeselectCard();

                present.microSd = false; // Stop attempting to use SD

                // Check reset count and prevent rolling reboot
                if (settings.resetCount < 5)
                {
                    if (settings.forceResetOnSDFail == true)
                        ESP.restart();
                }
                break;
            }
        }

        // Change to root directory. All new file creation will be in root.
        if (sd->chdir() == false)
        {
            systemPrintln("SD change directory failed");
            break;
        }

        if (createTestFile() == false)
        {
            systemPrintln("Failed to create test file. Format SD card with 'SD Card Formatter'.");
            displaySDFail(5000);
            break;
        }

        // Load firmware file from the microSD card if it is present
        microSDScanForFirmware();

        // Mark card not yet usable for logging
        sdCardSize = 0;
        outOfSDSpace = true;

        systemPrintf("microSD: Online @ %s\r\n", getTimeStamp());
        online.microSD = true;
        break;
    }

    // Free the semaphore
    if (sdCardSemaphore && gotSemaphore)
        xSemaphoreGive(sdCardSemaphore); // Make the file system available for use
}

//----------------------------------------
// Stop the SD layer
//----------------------------------------
void endSD(bool alreadyHaveSemaphore, bool releaseSemaphore)
{
    // Stop size check if running
    while (task.sdSizeCheckTaskRunning == true)
    {
        task.sdSizeCheckTaskStopRequest = true;
        delay(1000);
    }

    // Disable logging
    endLogging(alreadyHaveSemaphore, false);

    // Done with the SD card
    if (online.microSD)
    {
        sd->end();

        online.microSD = false;
        systemPrintf("microSD: Offline @ %s\r\n", getTimeStamp());
    }

    // Free the caches for the microSD card
    if (sd)
    {
        delete sd;
        sd = nullptr;
    }

    // Release the semaphore
    if (releaseSemaphore)
        xSemaphoreGive(sdCardSemaphore);
}

//----------------------------------------
// We want the GNSS UART interrupts to be pinned to core 0 to avoid competing with I2C interrupts
// We do not start the UART for GNSS->BT reception here because the interrupts would be pinned to core 1
// We instead start a task that runs on core 0, that then begins serial
// See issue: https://github.com/espressif/arduino-esp32/issues/3386
//----------------------------------------
void beginGnssUart()
{
    if (present.gnss_to_uart == false)
        return;

    size_t length;
    TaskHandle_t taskHandle;

    // Determine the length of data to be retained in the ring buffer
    // after discarding the oldest data
    length = settings.gnssHandlerBufferSize;
    rbOffsetEntries = (length >> 1) / AVERAGE_SENTENCE_LENGTH_IN_BYTES;
    length = settings.gnssHandlerBufferSize + (rbOffsetEntries * sizeof(RING_BUFFER_OFFSET));
    ringBuffer = nullptr;

    // Never freed...
    if (rbOffsetArray == nullptr)
        rbOffsetArray = (RING_BUFFER_OFFSET *)rtkMalloc(length, "Ring buffer (rbOffsetArray)");

    if (!rbOffsetArray)
    {
        rbOffsetEntries = 0;
        systemPrintln("ERROR: Failed to allocate the ring buffer!");
    }
    else
    {
        ringBuffer = (uint8_t *)&rbOffsetArray[rbOffsetEntries];
        rbOffsetArray[0] = 0;

        if (task.gnssUartPinnedTaskRunning == false)
        {
            task.gnssUartPinnedTaskRunning = true; // The xTaskCreate runs and completes nearly immediately. Mark start
                                                   // here and check for completion.

            if (xTaskCreatePinnedToCore(
                    pinGnssUartTask,
                    "GnssUartStart", // Just for humans
                    2000,            // Stack Size
                    nullptr,         // Task input parameter
                    0, // Priority, with 3 (configMAX_PRIORITIES - 1) being the highest, and 0 being the lowest
                    &taskHandle,                                // Task handle
                    settings.gnssUartInterruptsCore) != pdPASS) // Core where task should run, 0=core, 1=Arduino
            {
                systemPrintln("ERROR: Failed to create GnssUartStart task");
                task.gnssUartPinnedTaskRunning = false;
            }
        }

        while (task.gnssUartPinnedTaskRunning == true) // Wait for task to complete run
            delay(1);
    }
}

//----------------------------------------
//----------------------------------------
void forceGnssCommunicationRate(uint32_t &platformGnssCommunicationRate)
{
    if (productVariant == RTK_TORCH)
    {
        // Override user setting. Required because beginGnssUart() is called before beginBoard().
        platformGnssCommunicationRate = 115200;
    }
    else if (productVariant == RTK_POSTCARD || productVariant == RTK_TORCH_X2)
    {
        // LG290P communicates at 460800bps.
        platformGnssCommunicationRate = 115200 * 4;
    }
    else if (productVariant == RTK_EVK)
    {
        // ZED defaults to 38400. settings.dataPortBaud defaults to 230400
        // Keep the baud rate at settings.dataPortBaud for now
        // I.e. nothing to do here...?
    }
    else if (productVariant == RTK_FACET_MOSAIC)
    {
        // Start the hardware at the dataPortBaud rate. This is similarly set in GNSS_MOSAIC::begin().
        platformGnssCommunicationRate = settings.dataPortBaud;
    }
    else if (productVariant == RTK_FACET_FP)
    {
        if (settings.detectedGnssReceiver == GNSS_RECEIVER_LG290P)
        {
            // LG290P communicates at 460800bps.
            platformGnssCommunicationRate = 115200 * 4;
        }
        else if (settings.detectedGnssReceiver == GNSS_RECEIVER_MOSAIC_X5)
        {
            // Mosaic defaults to 115200, but mosaicIsPresentOnFacetFP() increases COM1 to 460800bps
            platformGnssCommunicationRate = 115200 * 4;
        }
        else if ((settings.detectedGnssReceiver == GNSS_RECEIVER_F9P) ||
                 (settings.detectedGnssReceiver == GNSS_RECEIVER_X20P))
        {
            // ZED defaults to 38400. settings.dataPortBaud defaults to 230400
            // Keep the baud rate at settings.dataPortBaud for now
            // gnss->setTilt() will set serialGNSS to 115200 if needed
            // I.e. nothing to do here...
        }
        else
        {
            // If we don't know the GNSS receiver, default to 115200
            platformGnssCommunicationRate = 115200;
        }
    }
    else
    {
        systemPrintln("Error: Unhandled GNSS communication rate");
    }

    // Don't copy the rate into settings.dataPortBaud. On Postcard and Torch X2 that setting is the user's
    // DATA port rate (LG290P UART to the USB hub), not the ESP32 to GNSS rate
}

//----------------------------------------
// Assign GNSS UART interrupts to the core that started the task. See:
// https://github.com/espressif/arduino-esp32/issues/3386
//----------------------------------------
void pinGnssUartTask(void *pvParameters)
{
    // Start notification
    if (settings.printTaskStartStop)
        systemPrintln("Task pinGnssUartTask started");

    // Use UART1 on the ESP32 for communication with the GNSS module
    // Shown as UART1 on these schematics: Torch, Facet FP
    // Not specified on EVK, Postcard and Facet mosaic-X5
    if (serialGNSS == nullptr)
        serialGNSS = new HardwareSerial(1);
    if (serialGNSS == nullptr)
    {
        systemPrintln("ERROR: Failed to allocate serialGNSS");
        task.gnssUartPinnedTaskRunning = false;
        vTaskDelete(nullptr);
        return;
    }

    serialGNSS->setRxBufferSize(settings.uartReceiveBufferSize);
    serialGNSS->setTimeout(settings.serialTimeoutGNSS); // Requires serial traffic on the UART pins for detection

    if (pin_GnssUart_RX == PIN_UNDEFINED || pin_GnssUart_TX == PIN_UNDEFINED)
        reportFatalError("Illegal UART pin assignment.");

    uint32_t platformGnssCommunicationRate =
        settings.dataPortBaud; // Default to 230400bps for ZED. This limits GNSS fixes at 4Hz but allows SD buffer to be
                               // reduced to 6k.

    forceGnssCommunicationRate(platformGnssCommunicationRate);

    serialGNSS->begin(platformGnssCommunicationRate, SERIAL_8N1, pin_GnssUart_RX,
                      pin_GnssUart_TX); // Start UART on platform dependent pins for SPP. The GNSS will be
                                        // configured to output NMEA over its UART at the same rate.

    // Reduce threshold value above which RX FIFO full interrupt is generated
    // Allows more time between when the UART interrupt occurs and when the FIFO buffer overruns
    serialGNSS->setRxFIFOFull(settings.serialGNSSRxFullThreshold);

    // Stop notification
    if (settings.printTaskStartStop)
        systemPrintln("Task pinGnssUartTask stopped");
    task.gnssUartPinnedTaskRunning = false;
    vTaskDelete(nullptr); // Delete task once it has run once
}

//----------------------------------------
// Initialize UART 2
//----------------------------------------
void beginGnssUart2()
{
    if (present.gnss_to_uart2 == false)
        return;

    // Use UART2 on the ESP32 to communicate with the mosaic
    // (UART1 is already allocated to serialGNSS)
    serial2GNSS = new HardwareSerial(2);
    if (serial2GNSS == nullptr)
    {
        systemPrintln("ERROR: Failed to allocate serial2GNSS");
        return;
    }

    serial2GNSS->setRxBufferSize(1024 * 1);

    serial2GNSS->begin(115200, SERIAL_8N1, pin_GnssUart2_RX, pin_GnssUart2_TX);
}

//----------------------------------------
// Configure UART2 serial port shared between LoRa and Tilt
// This only applies to the FP. The Torch has tilt connected direct to ESP UART0 (shared with USB)
//----------------------------------------
bool beginUart2Serial()
{
    // Determine if serial port is already configured
    if (uart2Serial)
        return true;

    // Allocate the serial port object
    uart2Serial = new HardwareSerial(2);

    // Determine if the allocation failed
    if (uart2Serial == nullptr)
    {
        systemPrintf("ERROR: Failed to allocate the uart2Serial port!\r\n");
        return false;
    }

    // Configure the serial port
    uart2Serial->setRxBufferSize(settings.uartReceiveBufferSize);
    uart2Serial->setTimeout(settings.serialTimeoutGNSS); // Requires serial traffic on the UART pins for detection
    uart2Serial->begin(115200, SERIAL_8N1, pin_IMU_RX, pin_IMU_TX);
    return true;
}

//----------------------------------------
// USB serial (UART0) baud rate
// Only two rates are allowed so a user who has forgotten the setting has only one other rate to try
//----------------------------------------
bool usbSerialBaudIsAllowed(uint32_t baudRate)
{
    if (baudRate == 115200)
        return true;

    // Torch: the USB serial path (through U18 to the CH342) is not reliable at 921600
    if (productVariant == RTK_TORCH)
        return false;

    return (baudRate == 921600);
}

//----------------------------------------
// Change the rate UART0 uses while connected to USB
//----------------------------------------
void usbSerialSetBaud(uint32_t baudRate)
{
    usbSerialBaudActive = baudRate;

    // On Torch, UART0 may be muxed to LoRa. muxSelectUsb() applies the rate when USB is reconnected.
    // On Facet FP, UART0 may be on the EXT connector. extPortApply() applies the rate when USB is reconnected.
    if (usbSerialIsSelected && (extPortIsSelected() == false))
        uart0SetBaud(baudRate, SERIAL_8N1);
}

//----------------------------------------
// Change the UART0 rate, if needed
// Use end() then begin(), as the other UART0 rate changes do, rather than updateBaudRate()
//----------------------------------------
void uart0SetBaud(uint32_t baudRate, uint32_t serialConfig)
{
    static uint32_t currentSerialConfig = SERIAL_8N1;
    if ((baudRate == uart0BaudCurrent) && (serialConfig == currentSerialConfig))
        return;

    Serial.flush(); // Finish sending at the old rate
    Serial.end();   // We must end before we begin otherwise the UART settings are corrupted
    Serial.begin(baudRate, serialConfig);
    serialInputClear(&Serial);
    uart0BaudCurrent = baudRate;
    currentSerialConfig = serialConfig;
}

//----------------------------------------
// Move UART0 from the 115200bps boot rate to settings.usbSerialBaud
// Must be called after the direct connect modes, which expect UART0 at their own fixed rates
//----------------------------------------
void beginUsbSerial()
{
    if (usbSerialBaudIsAllowed(settings.usbSerialBaud) == false)
        settings.usbSerialBaud = 115200;

    if (settings.usbSerialBaud == usbSerialBaudActive)
        return;

    // Announce the change at the boot rate so a user who has forgotten the setting can find it
    systemPrintf("Changing USB serial to %dbps. Set your terminal to %dbps to see the rest of the boot.\r\n",
                 settings.usbSerialBaud, settings.usbSerialBaud);
    usbSerialSetBaud(settings.usbSerialBaud);
}

//----------------------------------------
// Facet FP EXT connector (RS232)
// The EXT connector is reached from ESP32 UART0, the serial console, through SW1 and SW2. Moving the console
// to EXT disconnects it from USB. beginGpioExpanderSwitches() connects UART0 to USB at every boot.
//----------------------------------------
static const uint32_t extPortAllowedRates[] = {4800, 9600, 19200, 38400, 57600, 115200, 230400};

bool extPortBaudIsAllowed(uint32_t baudRate)
{
    for (int x = 0; x < (int)(sizeof(extPortAllowedRates) / sizeof(extPortAllowedRates[0])); x++)
        if (extPortAllowedRates[x] == baudRate)
            return true;
    return false;
}

// Returns true when the serial console is on the EXT connector
bool extPortIsSelected()
{
    return (productVariant == RTK_FACET_FP) && online.gpioExpanderSwitches && settings.enableExtPort;
}

// Connect the serial console to the EXT connector or USB, as settings.enableExtPort selects
void extPortApply()
{
    if ((productVariant != RTK_FACET_FP) || (online.gpioExpanderSwitches == false))
        return;

    if (extPortBaudIsAllowed(settings.extPortBaud) == false)
        settings.extPortBaud = 115200;

    // SW1 (expander pin 0) is high while the console is on the EXT connector
    int switches = gpioExpanderSwitchesRead();
    bool onExtPort = (switches >= 0) && (switches & (1 << gpioExpanderSwitch_S1));

    if (settings.enableExtPort)
    {
        if (onExtPort == false)
        {
            // Tell the USB user where the console went before it goes
            systemPrintf("Serial console moving to the EXT connector at %dbps. Turn off enableExtPort (Web Config, "
                         "Bluetooth or the EXT connector) to return it to USB.\r\n",
                         settings.extPortBaud);
            Serial.flush();
            gpioExpanderSelectExtPort();

            // Leave all menus and command modes, so the unit runs normally and its buttons work (ie, to enter
            // Web Config)
            forceMenuExit = true;
            uart0SetBaud(settings.extPortBaud, SERIAL_8N1);
            extPortDiscardSwitchGlitch();
        }
        else
            uart0SetBaud(settings.extPortBaud, SERIAL_8N1);
    }
    else if (onExtPort)
    {
        // Tell the EXT user the connection is ending before it goes
        systemPrintln("EXT RS232 connection terminated. The serial console is now on USB. To enable the EXT "
                      "connection again, use Web Config, Bluetooth or USB serial.");
        Serial.flush();
        gpioExpanderSelectUsbSerial();
        uart0SetBaud(usbSerialBaudActive, SERIAL_8N1);
        extPortDiscardSwitchGlitch();
        systemPrintln("Serial console is on USB");

        // Leave all menus: nobody may be on USB to use them, and the buttons don't work in the menus
        forceMenuExit = true;
    }
}

// Moving SW1 can glitch the UART0 RX line. The glitch arrives as a 0x00 byte and opens the menu ("Unknown choice").
// uart0SetBaud() clears the input only when the rate changes, so clear it after every switch.
void extPortDiscardSwitchGlitch()
{
    delay(2); // Let a glitch byte finish arriving (one character at 4800bps)
    serialInputClear(&Serial);
}

// Called after enableExtPort or extPortBaud is set from the CLI or Web Config
bool extPortAfterCommand(const char *settingName, void *settingData, int settingType)
{
    extPortApply();
    return true;
}

//----------------------------------------
// Start the NVM file system
//----------------------------------------
void beginFS()
{
    if (online.fs == false)
    {
        // Formatting erases every settings profile and stored key, so only format when the file system
        // can't be mounted twice in a row
        bool mounted = LittleFS.begin(false);
        if (mounted == false)
        {
            delay(10);
            mounted = LittleFS.begin(false);
        }
        if (mounted == false)
        {
            systemPrintln("Error: LittleFS is damaged and is being formatted. Settings and passwords stored on "
                          "this device are lost.");
            mounted = LittleFS.begin(true);
        }

        if (mounted == false)
        {
            systemPrintln("Error: LittleFS not online");
        }
        else
        {
            systemPrintln("LittleFS Started");
            online.fs = true;

            if (settings.debugSettings)
            {
                systemPrintf("LittleFS total bytes: %d\r\n", LittleFS.totalBytes());
                systemPrintf("LittleFS used bytes: %d\r\n", LittleFS.usedBytes());
            }
        }
    }
}

//----------------------------------------
// Begin interrupts
//----------------------------------------
void beginInterrupts()
{
    if (present.timePulseInterrupt ==
        true) // If the GNSS Time Pulse is connected, use it as an interrupt to set the clock accurately
    {
        DMW_if systemPrintf("pin_GNSS_TimePulse: %d\r\n", pin_GNSS_TimePulse);
        pinMode(pin_GNSS_TimePulse, INPUT);
        attachInterrupt(pin_GNSS_TimePulse, tpISR, RISING);
    }
}

//----------------------------------------
// Start ticker tasks for LEDs and beeper
//----------------------------------------
void tickerBegin()
{
    if (pin_bluetoothStatusLED != PIN_UNDEFINED)
    {
        ledcAttach(pin_bluetoothStatusLED, pwmFreq, pwmResolution);
        ledcWrite(pin_bluetoothStatusLED, 255); // Turn on BT LED at startup
        // Attach happens in bluetoothStart()
    }

    if (pin_gnssStatusLED != PIN_UNDEFINED)
    {
        ledcAttach(pin_gnssStatusLED, pwmFreq, pwmResolution);
        ledcWrite(pin_gnssStatusLED, 0);                                  // Turn off GNSS LED at startup
        gnssLedTask.detach();                                             // Turn off any previous task
        gnssLedTask.attach(1.0 / gnssTaskUpdatesHz, tickerGnssLedUpdate); // Rate in seconds, callback
    }

    if (pin_batteryStatusLED != PIN_UNDEFINED)
    {
        ledcAttach(pin_batteryStatusLED, pwmFreq, pwmResolution);
        ledcWrite(pin_batteryStatusLED, 0);                                        // Turn off battery LED at startup
        batteryLedTask.detach();                                                   // Turn off any previous task
        batteryLedTask.attach(1.0 / batteryTaskUpdatesHz, tickerBatteryLedUpdate); // Rate in seconds, callback
    }

    if (pin_beeper != PIN_UNDEFINED)
    {
        beepTask.detach();                                          // Turn off any previous task
        beepTask.attach(1.0 / beepTaskUpdatesHz, tickerBeepUpdate); // Rate in seconds, callback
    }

    // Beep at power on if we are not locally compiled or a release candidate
    if (ENABLE_DEVELOPER == false)
    {
        beepOn();
        delay(250);
    }
    beepOff();
}

//----------------------------------------
// Stop any ticker tasks and PWM control
//----------------------------------------
void tickerStop()
{
    bluetoothLedTask.detach();
    gnssLedTask.detach();
    batteryLedTask.detach();

    ledcDetach(pin_bluetoothStatusLED);
    ledcDetach(pin_gnssStatusLED);
    ledcDetach(pin_batteryStatusLED);
}

//----------------------------------------
// Configure the battery fuel gauge
//----------------------------------------
void beginFuelGauge()
{
    if (present.fuelgauge_max17048 == true)
    {
        // Set up the MAX17048 LiPo fuel gauge
        if (lipo.begin(*i2c_0) == false)
        {
            systemPrintln("Fuel gauge not detected");
            return;
        }

        online.batteryFuelGauge = true;

        // Always use hibernate mode
        if (lipo.getHIBRTActThr() < 0xFF)
            lipo.setHIBRTActThr((uint8_t)0xFF);
        if (lipo.getHIBRTHibThr() < 0xFF)
            lipo.setHIBRTHibThr((uint8_t)0xFF);

        systemPrintln("Fuel gauge configuration complete");

        checkBatteryLevels(); // Force check so you see battery level immediately at power on

        // Check to see if we are dangerously low
        if (batteryLevelPercent < 5 && batteryChargingPercentPerHour < 0.5) // 5% and not charging
        {
            systemPrintf("Battery too low: %d%%. Charging rate: %0.1f%%/hr. Please charge. Shutting down...\r\n",
                         batteryLevelPercent, batteryChargingPercentPerHour);

            if (online.display == true)
                displayMessage("Charge Battery", 0);

            delay(2000);

            powerDown(false); // Don't display 'Shutting Down'
        }
    }
#ifdef COMPILE_BQ40Z50
    else if (present.fuelgauge_bq40z50 == true)
    {
        if (bq40z50Battery == nullptr)
            bq40z50Battery = new BQ40Z50;

        if (bq40z50Battery == nullptr)
        {
            systemPrintln("BQ40Z50 failed new");
            return;
        }

        if (bq40z50Battery->begin(*i2c_0) == false)
        {
            systemPrintln("BQ40Z50 not detected");
            delete bq40z50Battery;
            bq40z50Battery = nullptr;
            return;
        }

        online.batteryFuelGauge = true;

        systemPrintln("Fuel gauge configuration complete");

        checkBatteryLevels(); // Force check so you see battery level immediately at power on

        // Check to see if we are dangerously low
        if ((batteryLevelPercent < 5) && (isCharging() == false)) // 5% and not charging
        {
            // Currently only the Torch uses the BQ40Z50 and it does not have software shutdown
            // So throw a warning, but don't do anything else.
            systemPrintln("Battery too low. Please charge.");

            // If future platforms use the BQ40Z50 and have software shutdown, allow it
            // but avoid blocking Torch with the infinite loop of powerDown().

            // systemPrintln("Battery too low. Please charge. Shutting down...");

            // if (online.display == true)
            //     displayMessage("Charge Battery", 0);

            // delay(2000);

            // powerDown(false); // Don't display 'Shutting Down'
        }
    }
#endif // COMPILE_BQ40Z50
}

//----------------------------------------
// Configure the battery charger IC
//----------------------------------------
void beginCharger()
{
    if (present.charger_mp2762a == true)
    {
        // Set pre-charge defaults for the MP2762A
        // See issue: https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues/240
        if (mp2762Begin(i2c_0, 6600, 880) == false)
            systemPrintln("MP2762A charger failed to initialize");
    }
}

//----------------------------------------
// Start the button input task
//----------------------------------------
void beginButtons()
{
    if (present.button_powerHigh == false && present.button_powerLow == false && present.button_mode == false &&
        present.button_function == false && present.gpioExpanderButtons == false)
        return;

    TaskHandle_t taskHandle;

    // Validate the button pins - so we don't need to do it below
    if (present.button_powerLow == true && pin_powerButton == PIN_UNDEFINED)
        reportFatalError("Illegal power button assignment.");
    if (present.button_powerHigh == true && pin_powerButton == PIN_UNDEFINED)
        reportFatalError("Illegal power button assignment.");
    if (present.button_mode == true && pin_modeButton == PIN_UNDEFINED)
        reportFatalError("Illegal mode button assignment.");
    if (present.button_function == true && pin_modeButton == PIN_UNDEFINED)
        reportFatalError("Illegal function button assignment.");

    int buttonCount = 0;
    int allowedButtons = 1;
    if (present.button_powerLow == true)
        buttonCount++;
    if (present.button_powerHigh == true)
        buttonCount++;
    if (present.button_mode == true)
        buttonCount++;
    if (present.button_function == true)
    {
        buttonCount++;
        allowedButtons++;
    }
    if (present.gpioExpanderButtons == true)
        buttonCount++;

    if (buttonCount != allowedButtons)
        reportFatalError("Illegal button assignment.");

    // Postcard button uses an I2C expander
    // Avoid using the button library
    if (present.gpioExpanderButtons == true)
    {
        if (beginGpioExpanderButtons(0x20) == false) // This updates online.gpioExpanderButtons
        {
            systemPrintln("Portability Shield not detected");

            present.microSd = false;

            return;
        }
    }
    else
    {
        // Use the Button library
        if (present.button_powerLow == true)
        {
            // Torch X2 and Facet mosaic have just one power/setup button
            powerBtn = new Button(pin_powerButton);
            // Facet FP has a power button (GPIO) and function button (Mode or Fn)
            if (present.button_function == true)
                functionBtn = new Button(pin_modeButton);
        }

        // Torch power/setup button
        else if (present.button_powerHigh == true)
            powerBtn = new Button(pin_powerButton, 25, true,
                                  false); // Turn off inversion. Needed for buttons that are high when pressed.

        // EVK Mode button
        else if (present.button_mode == true)
            functionBtn = new Button(pin_modeButton);

        // Unknown
        else
            systemPrintf("Error: Uncaught button configuration");

        // Begin the Button instances
        if (powerBtn != nullptr)
        {
            powerBtn->begin();
            online.powerButton = true;
        }
        else
        {
            if (present.button_powerHigh || present.button_powerLow)
                systemPrintln("Failed to begin power button. Continuing...");
        }

        if (functionBtn != nullptr)
        {
            functionBtn->begin();
            online.functionButton = true;
        }
        else
        {
            if (present.button_function)
                systemPrintln("Failed to begin function button. Continuing...");
            if (present.button_mode)
                systemPrintln("Failed to begin mode button. Continuing...");
        }
    }

    // If any button needs it, start the button task
    if (online.powerButton == true || online.functionButton == true || online.gpioExpanderButtons == true)
    {
        // Starts task for monitoring button presses
        if (!task.buttonCheckTaskRunning)
        {
            if (xTaskCreate(buttonCheckTask,
                            "BtnCheck",          // Just for humans
                            buttonTaskStackSize, // Stack Size
                            nullptr,             // Task input parameter
                            buttonCheckTaskPriority,
                            &taskHandle) != pdPASS) // Task handle
                systemPrintln("ERROR: Failed to create BtnCheck task");
        }
    }
}

//----------------------------------------
// Depending on platform and previous power down state, set system state
//----------------------------------------
void beginSystemState()
{
    if (systemState > STATE_NOT_SET)
    {
        systemPrintln("Unknown state - factory reset");
        factoryReset(false); // We do not have the SD semaphore
    }

    // Set the default previous state
    if (settings.lastState == STATE_NOT_SET) // Default
    {
        systemState = productVariantProperties->defaultSystemState;
        settings.lastState = systemState;
    }

    if (productVariant == RTK_EVK)
    {
        // Return to either NTP, Base or Rover Not Started. The last state previous to power down.
        systemState = settings.lastState;
    }
    else if (productVariant == RTK_FACET_MOSAIC)
    {
        // Return to either NTP, Base or Rover Not Started. The last state previous to power down.
        systemState = settings.lastState;
    }
    else if (productVariant == RTK_TORCH)
    {
        // Return to either Base or Rover Not Started. The last state previous to power down.
        systemState = settings.lastState;
    }
    else if (productVariant == RTK_POSTCARD)
    {
        // Return to either Rover or Base Not Started. The last state previous to power down.
        systemState = settings.lastState;
    }
    else if (productVariant == RTK_FACET_FP)
    {
        // Return to either Rover or Base Not Started. The last state previous to power down.
        systemState = settings.lastState;
    }
    else if (productVariant == RTK_TORCH_X2)
    {
        // Return to either Base or Rover Not Started. The last state previous to power down.
        systemState = settings.lastState;
    }
    else
    {
        systemPrintf("beginSystemState: Unknown product variant: %d\r\n", productVariant);
    }
}

//----------------------------------------
// Create the idle time monitoring tasks
//----------------------------------------
void beginIdleTasks()
{
    if (settings.enablePrintIdleTime == true)
    {
        char taskName[32];

        for (int index = 0; index < MAX_CPU_CORES; index++)
        {
            snprintf(taskName, sizeof(taskName), "IdleTask%d", index);
            if (idleTaskHandle[index] == nullptr)
            {
                if (xTaskCreatePinnedToCore(
                        idleTask,
                        taskName, // Just for humans
                        2000,     // Stack Size
                        nullptr,  // Task input parameter
                        0, // Priority, with 3 (configMAX_PRIORITIES - 1) being the highest, and 0 being the lowest
                        &idleTaskHandle[index], // Task handle
                        index) != pdPASS)       // Core where task should run, 0=core, 1=Arduino
                    systemPrintf("ERROR: Failed to create %s task\r\n", taskName);
            }
        }
    }
}

//----------------------------------------
// Torch has no ID resistors. We need to test the I2C bus to detect a Torch
//----------------------------------------
void testI2cDevices()
{
    TaskHandle_t taskHandle;

    if (i2c_0 == nullptr)
        i2c_0 = new TwoWire(0);

    // Complete the power-up delay for a power-controlled I2C bus
    if (i2cPowerUpDelay)
        while (millis() < i2cPowerUpDelay)
            ;

    // if (settings.printTaskStartStop) // Settings have not yet been loaded
    //  systemPrintf("Task pinI2CDetectTask will be run on core %d%s\r\n",
    //      settings.i2cInterruptsCore, settings.i2cInterruptsCore == 1 ? " (Arduino)" : "");

    if (task.i2cDetectTaskRunning == false)
    {
        if (xTaskCreatePinnedToCore(
                pinI2CDetectTask,
                "I2CDetect", // Just for humans
                3000,        // Stack Size
                nullptr,     // Task input parameter
                0,           // Priority, with 3 (configMAX_PRIORITIES - 1) being the highest, and 0 being the lowest
                &taskHandle, // Task handle
                settings.i2cInterruptsCore) != pdPASS) // Core where task should run, 0=core, 1=Arduino
        {
            systemPrintln("ERROR: Failed to create I2CDetect task");
        }
        else
        {
            // Wait for task to start running
            while (task.i2cDetectTaskRunning == false)
                delay(1);
        }
    }

    // Wait for task to complete
    while (task.i2cDetectTaskRunning == true)
        delay(1);
}

//----------------------------------------
// Assign I2C interrupts to the core that started the task. See: https://github.com/espressif/arduino-esp32/issues/3386
//----------------------------------------
void pinI2CDetectTask(void *pvParameters)
{
    task.i2cDetectTaskRunning = true;

    // Start notification
    // if (settings.printTaskStartStop) // Settings have not yet been loaded
    // systemPrintln("Task pinI2CDetectTask started");

    // Check if unique ICs are on the Torch I2C bus
    int pin_SDA = 15;
    int pin_SCL = 4;

    i2c_0->begin(pin_SDA, pin_SCL); // SDA, SCL

    // 0x0B - BQ40Z50 Li-Ion Battery Pack Manager / Fuel gauge
    bool bq40z50Present = i2cIsDevicePresent(i2c_0, 0x0B);

    // 0x5C - MP2762A Charger
    bool mp2762aPresent = i2cIsDevicePresent(i2c_0, 0x5C);

    // 0x08 - HUSB238 - USB C PD Sink Controller
    bool husb238Present = i2cIsDevicePresent(i2c_0, 0x08);

    // 0x10 - Authentication Coprocessor
    // The authentication coprocessor can be asleep. It needs special treatment
    bool mfiPresent = i2cIsDeviceRegisterPresent(i2c_0, 0x10, 0x00, 0x07);

    i2c_0->end();

    // Proceed with Torch ID only if MFi is absent (Torch X2 has MFi, and ID resistors)
    if (mfiPresent == false)
    {
        if (bq40z50Present || mp2762aPresent || husb238Present)
        {
            productVariant = RTK_TORCH;
            if (bq40z50Present == false)
                systemPrintln("Error: Torch ID'd with no BQ40Z50 present");

            if (mp2762aPresent == false)
                systemPrintln("Error: Torch ID'd with no MP2762A present");

            if (husb238Present == false)
                systemPrintln("Error: Torch ID'd with no HUSB238 present");
        }
    }

    // Stop notification
    // if (settings.printTaskStartStop) // Settings have not yet been loaded
    // systemPrintln("Task pinI2CDetectTask stopped");

    task.i2cDetectTaskRunning = false;
    vTaskDelete(nullptr); // Delete task once it has run once
}

//----------------------------------------
// Allocate the I2C controller objects
//----------------------------------------
void allocateI2C()
{
    if (i2c_0 == nullptr) // i2c_0 could have been instantiated by identifyBoard
        i2c_0 = new TwoWire(0);
    if (i2c_0 == nullptr)
        reportFatalError("ERROR: Failed to allocate i2c_0 object!");

    if (present.i2c1 == true)
    {
        if (i2c_1 == nullptr)
            i2c_1 = new TwoWire(1);
        if (i2c_1 == nullptr)
            reportFatalError("ERROR: Failed to allocate i2c_1 object!");
    }
}

//----------------------------------------
// Initialize the I2C controllers
//
// i2c_0 is always present
// i2c_1 is only present on EVK and Postcard:
//   EVK: i2c_1 is connected to the OLED (only)
//   Postcard: i2c_1 is the Qwiic bus, which may or may not have an authentication coprocessor connected.
//             If the coprocessor is detected, i2cAuthCoPro is set to i2c_1 by i2cBusEnumerate.
// So, we don't actually care if i2cBusInitialization(i2c_1 fails...
//----------------------------------------
bool beginI2C()
{
    if (online.i2c == true)
        return true;

    // Allocate the I2C objects. Redundant - already allocated by beginI2CTask()
    allocateI2C();

    // Complete the power-up delay for a power-controlled I2C bus
    if (i2cPowerUpDelay)
        while (millis() < i2cPowerUpDelay)
            ;

    // Initialize I2C bus 1
    if (present.i2c1)
    {
        int bus1speed = 100;
        if (present.i2c1BusSpeed_400 == true)
            bus1speed = 400;

        if (pin_I2C1_SDA == PIN_UNDEFINED || pin_I2C1_SCL == PIN_UNDEFINED)
            reportFatalError("Illegal I2C1 pin assignment.");

        // See notes above. We don't care if this 'fails'.
        // i2cBusEnumerate will print if initialization fails or no devices are detected
        i2cBusInitialization(i2c_1, 1, pin_I2C1_SDA, pin_I2C1_SCL, bus1speed);
    }

    // Initialize I2C bus 0
    int bus0speed = 100;
    if (present.i2c0BusSpeed_400 == true)
        bus0speed = 400;

    if (pin_I2C0_SDA == PIN_UNDEFINED || pin_I2C0_SCL == PIN_UNDEFINED)
        reportFatalError("Illegal I2C0 pin assignment.");
    // i2cBusEnumerate will print if initialization fails or no devices are detected
    online.i2c = i2cBusInitialization(i2c_0, 0, pin_I2C0_SDA, pin_I2C0_SCL, bus0speed); // Update the I2C status

    return online.i2c;
}

//----------------------------------------
// Initialize the I2C task
//----------------------------------------
void beginI2CTask()
{
    if (online.i2c == true)
        return;

    TaskHandle_t taskHandle;

    // Allocate the I2C objects
    allocateI2C();

    if ((present.display_i2c0 == true) && (present.display_i2c1 == true))
        reportFatalError("Displays on both i2c_0 and i2c_1");

    if (present.display_i2c0 == true)
    {
        // Display is on standard Wire bus
        i2cDisplay = i2c_0;

        // Display splash screen for at least 1 second
        minSplashFor = 1000;
    }

    if (present.display_i2c1 == true)
    {
        if (present.i2c1 == false)
            reportFatalError("No i2c1 for display_i2c1");

        // Display is on I2C bus 1
        i2cDisplay = i2c_1;

        // Display splash screen for at least 1 second
        minSplashFor = 1000;
    }

    if (task.i2cPinnedTaskRunning == false)
    {
        if (xTaskCreatePinnedToCore(
                pinI2CTask,
                "I2CStart",  // Just for humans
                2000,        // Stack Size
                nullptr,     // Task input parameter
                0,           // Priority, with 3 (configMAX_PRIORITIES - 1) being the highest, and 0 being the lowest
                &taskHandle, // Task handle
                settings.i2cInterruptsCore) != pdPASS) // Core where task should run, 0=core, 1=Arduino
        {
            systemPrintln("ERROR: Failed to create I2CStart task");
        }
        else
        {
            // Wait for task to start running
            while (task.i2cPinnedTaskRunning == false)
                delay(1);
        }
    }

    // Wait for task to complete run
    while (task.i2cPinnedTaskRunning == true)
        delay(1);
}

//----------------------------------------
// Assign I2C interrupts to the core that started the task. See: https://github.com/espressif/arduino-esp32/issues/3386
//----------------------------------------
void pinI2CTask(void *pvParameters)
{
    task.i2cPinnedTaskRunning = true;

    // Start notification
    if (settings.printTaskStartStop)
        systemPrintln("Task pinI2CTask started");

    beginI2C();

    // Stop notification
    if (settings.printTaskStartStop)
        systemPrintln("Task pinI2CTask stopped");
    task.i2cPinnedTaskRunning = false;
    vTaskDelete(nullptr); // Delete task once it has run once
}

//----------------------------------------
// Assign I2C interrupts to the core that started the task. See: https://github.com/espressif/arduino-esp32/issues/3386
//----------------------------------------
bool i2cBusEnumerate(TwoWire *i2cBus, int i2cBusNumber)
{
    bool deviceFound = false;
    uint32_t timer;

    // Display the device addresses
    for (uint8_t addr = 0; addr < 127; addr++)
    {
        // begin/end wire transmission to see if the bus is responding correctly
        // All good: 0ms, response 2
        // SDA/SCL shorted: 1000ms timeout, response 5
        // SCL/VCC shorted: 14ms, response 5
        // SCL/GND shorted: 1000ms, response 5
        // SDA/VCC shorted: 1000ms, response 5
        // SDA/GND shorted: 14ms, response 5
        timer = millis();

        // The authentication coprocessor can be asleep. It needs special treatment
        if (addr == 0x10)
        {
            // This takes longer than 3ms to complete
            // Don't allow the code to reach else if ((millis() - timer) > 3)
            if (i2cIsDeviceRegisterPresent(i2cBus, addr, 0x00, 0x07))
            {
                if (deviceFound == false)
                {
                    systemPrintf("I2C-%d Devices:\r\n", i2cBusNumber);
                    deviceFound = true;
                }

                systemPrintf("  0x%02X - Authentication Coprocessor\r\n", addr);
                i2cAuthCoPro = i2cBus; // Record the bus
            }
        }
        else if (i2cIsDevicePresent(i2cBus, addr))
        {
            if (deviceFound == false)
            {
                systemPrintf("I2C-%d Devices:\r\n", i2cBusNumber);
                deviceFound = true;
            }

            switch (addr)
            {
            default: {
                systemPrintf("  0x%02X - Unknown\r\n", addr);
                break;
            }

            case 0x08: {
                systemPrintf("  0x%02X - HUSB238 Power Delivery Sink Controller\r\n", addr);
                break;
            }

            case 0x0B: {
                systemPrintf("  0x%02X - BQ40Z50 Battery Pack Manager / Fuel gauge\r\n", addr);
                break;
            }

            case 0x18: {
                systemPrintf("  0x%02X - PCA9557 GPIO Expander with Reset\r\n", addr);
                break;
            }

            case 0x19: {
                systemPrintf("  0x%02X - LIS2DH12 Accelerometer\r\n", addr);
                break;
            }

            case 0x20: {
                systemPrintf("  0x%02X - PCA9554 GPIO Expander with Interrupt (Postcard)\r\n", addr);
                break;
            }

            case 0x21: {
                systemPrintf("  0x%02X - PCA9554 GPIO Expander with Interrupt (Facet FP)\r\n", addr);
                break;
            }

            case 0x2C: {
                systemPrintf("  0x%02X - USB251xB USB Hub\r\n", addr);
                break;
            }

            case 0x36: {
                systemPrintf("  0x%02X - MAX17048 Fuel Gauge\r\n", addr);
                break;
            }

            case 0x3C: {
                systemPrintf("  0x%02X - SSD1306 OLED Driver (Facet FP)\r\n", addr);
                break;
            }

            case 0x3D: {
                systemPrintf("  0x%02X - SSD1306 OLED Driver (Postcard/EVK/mosaic)\r\n", addr);
                break;
            }

            case 0x42: {
                systemPrintf("  0x%02X - u-blox GNSS Receiver\r\n", addr);
                break;
            }

            case 0x48: {
                systemPrintf("  0x%02X - SSD168x e-Paper Driver (Facet FP)\r\n", addr);
                if (productVariant == RTK_FACET_FP)
                    present.display_type = DISPLAY_184x88;
                break;
            }

            case 0x5C: {
                systemPrintf("  0x%02X - MP27692A Power Management / Charger\r\n", addr);
                break;
            }

            case 0x60: {
                systemPrintf("  0x%02X - ATECC608A Cryptographic Coprocessor\r\n", addr);
                break;
            }
            }
        }
        else if ((millis() - timer) > 3)
        {
            systemPrintf("I2C-%d not responding\r\n", i2cBusNumber);
            return false;
        }
    }

    // Determine if any devices are on the bus
    if (!deviceFound)
        systemPrintf("No devices found on I2C-%d\r\n", i2cBusNumber);

    return deviceFound;
}

//----------------------------------------
// Assign I2C interrupts to the core that started the task. See: https://github.com/espressif/arduino-esp32/issues/3386
//----------------------------------------
bool i2cBusInitialization(TwoWire *i2cBus, int i2cBusNumber, int sda, int scl, int clockKHz)
{
    i2cBus->begin(sda, scl); // SDA, SCL - Start I2C on the core that was chosen when the task was started
    i2cBus->setClock(clockKHz * 1000);

    // Display the device addresses
    return i2cBusEnumerate(i2cBus, i2cBusNumber);
}

//----------------------------------------
// Read an I2C device register and check for an expected value
//----------------------------------------
bool i2cIsDeviceRegisterPresent(TwoWire *i2cBus, uint8_t deviceAddress, uint8_t registerAddress, uint8_t expectedValue)
{
    int maxRetries = 3;

    while (maxRetries > 0)
    {
        maxRetries--;
        delay(1);

        i2cBus->beginTransmission(deviceAddress);
        i2cBus->write(registerAddress);
        if (i2cBus->endTransmission() != 0)
            continue;

        i2cBus->requestFrom(deviceAddress, (uint8_t)1);
        if (i2cBus->available())
        {
            return (i2cBus->read() == expectedValue);
        }
    }

    return false;
}

//----------------------------------------
// Start task to determine SD card size
//----------------------------------------
void beginSDSizeCheckTask()
{
    if (xTaskCreate(sdSizeCheckTask,         // Function to call
                    "SDSizeCheck",           // Just for humans
                    sdSizeCheckStackSize,    // Stack Size
                    nullptr,                 // Task input parameter
                    sdSizeCheckTaskPriority, // Priority
                    nullptr) != pdPASS)      // Task handle
        systemPrintln("ERROR: Failed to create SDSizeCheck task");
}

//----------------------------------------
// Time Pulse ISR
// Triggered by the rising edge of the time pulse signal, indicates the top-of-second.
// Set the ESP32 RTC to UTC
//----------------------------------------
void tpISR()
{
    unsigned long millisNow = millis();
    if (!inMainMenu) // Skip this if the menu is open
    {
        if (online.rtc) // Only sync if the RTC has been set via PVT first
        {
            if (timTpUpdated) // Only sync if timTpUpdated is true - set by storeTIMTPdata on ZED platforms only
            {
                if ((millisNow - lastRTCSync) >
                    syncRTCInterval) // Only sync if it is more than syncRTCInterval since the last sync
                {
                    if ((millisNow - timTpArrivalMillis) < 999) // Only sync if the GNSS time is not stale
                    {
                        if (gnss->isFullyResolved()) // Only sync if GNSS time is fully resolved
                        {
                            if (gnss->getTimeAccuracy() < 5000) // Only sync if the tAcc is better than 5000ns
                            {
                                // To perform the time zone adjustment correctly, it's easiest if we convert the GNSS
                                // time and date into Unix epoch first and then apply the timeZone offset
                                uint32_t epochSecs = timTpEpoch;
                                uint32_t epochMicros = timTpMicros;
                                epochSecs += settings.timeZoneSeconds;
                                epochSecs += settings.timeZoneMinutes * 60;
                                epochSecs += settings.timeZoneHours * 60 * 60;

                                // When the main loop is busy (boot, GNSS configuration) a TIM-TP can reach
                                // storeTIMTPdata() after the pulse it describes, and would set the clock a second
                                // (or more) behind. So a sync is trusted only when a later pulse agrees with it:
                                // the clock set at one pulse must read the TIM-TP's second at the next sync.
                                struct timeval clockNow;
                                gettimeofday(&clockNow, nullptr);
                                bool agrees =
                                    ((uint32_t)(clockNow.tv_sec + ((clockNow.tv_usec >= 500000) ? 1 : 0)) == epochSecs);

                                // Set by a time pulse sync within the last few pulses, not yet confirmed
                                bool confirming = (rtcSyncd == false) && (gnssSyncTv.tv_sec != 0) &&
                                                  ((millisNow - lastRTCSync) < 2500);

                                if (rtcSyncd && (agrees == false))
                                {
                                    // The clock being served and the time pulse disagree by a whole second. Stop
                                    // serving time and sync again, with a confirming pulse.
                                    rtcSyncd = false;
                                    syncRTCInterval = 1000;
                                }
                                else
                                {
                                    // Set the internal system time
                                    rtc.setTime(epochSecs, epochMicros);

                                    lastRTCSync = millis();

                                    gnssSyncTv.tv_sec = epochSecs; // Store the timeval of the sync
                                    gnssSyncTv.tv_usec = epochMicros;

                                    if (rtcSyncd || (confirming && agrees))
                                    {
                                        rtcSyncd = true;

                                        if (syncRTCInterval < 59000) // From now on, sync every minute
                                            syncRTCInterval = 59000;
                                    }
                                    else
                                        syncRTCInterval = 1000; // Confirm at the next pulses
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

//----------------------------------------
// Display the product table, resistors voltages
//----------------------------------------
void displayProductResistorTable()
{
    int productCount = productPropertiesEntries - 1;
    int lowerThreshold[productCount];
    int expectedValue[productCount];
    int upperThreshold[productCount];
    int sortIndex[productCount];

    // Populate the tables
    for (int i = 0; i < productCount; i++)
    {
        sortIndex[i] = i;
        const productProperties * prop = &productPropertiesTable[i];

        // A value of zero for r2 indicates no resistor network present
        if (prop->r2)
        {
            upperThreshold[i] = ceil(computeThreshold(prop->r1, prop->r2, prop->tolerancePercentage));
            expectedValue[i] = computeThreshold(prop->r1, prop->r2, 0);
            lowerThreshold[i] = floor(computeThreshold(prop->r1, prop->r2, -prop->tolerancePercentage));
        }
        else
        {
            upperThreshold[i] = 0;
            expectedValue[i] = 0;
            lowerThreshold[i] = 0;
        }
    }

    // Perform a bubble on the values to order the values high to low
    for (int i = 0; i < productCount - 1; i++)
    {
        const productProperties * prodI = &productPropertiesTable[sortIndex[i]];
        int vI = (prodI->r2 == 0) ? 0 : expectedValue[sortIndex[i]];
        for (int j = i + 1; j < productCount; j++)
        {
            const productProperties * prodJ = &productPropertiesTable[sortIndex[j]];
            int vJ = (prodJ->r2 == 0) ? 0 : expectedValue[sortIndex[j]];
            if (vI < vJ)
            {
                // Swap the two index values
                int temp = sortIndex[i];
                sortIndex[i] = sortIndex[j];
                sortIndex[j] = temp;
                prodI = prodJ;
                vI = vJ;
            }
        }
    }

    // Display the table header
    systemPrintln();
    systemPrintln("                 R1 K Ohms           R2 K Ohms");
    systemPrintf( "%d.%03d Volts -----/\\/\\/\\/\\/----+----/\\/\\/\\/\\/----- Ground\r\n",
                  MAX_ADC_VOLTAGE / 1000, MAX_ADC_VOLTAGE % 1000);
    systemPrintln("                              |");
    systemPrintf("                     ADC input: %d mVolts\r\n",
                 readBoardIdValue());
    systemPrintln("                              |");
    systemPrintln("                              V");
    systemPrintln("  K Ohms                 Millivolts             Max");
    systemPrintln(" R1    R2  Tolerance High Expected  Low Delta  uAmps  Product");
    systemPrintln("----  ---- --------- ------------------------  -----  ------------------------");

    // Walk the list of products
    for (int i = 0; i < productCount; i++)
    {
        int j = sortIndex[i];
        const productProperties * prop = &productPropertiesTable[j];

        // Get the product name
        char productName[64];
        const char * brand = getBrandAttributeFromBrand(prop->brand)->name;
        const char * product = prop->name;
        strcpy(productName, brand);
        strcat(productName, " ");
        if (prop->rtkPrefix)
            strcat(productName, "RTK ");
        strcat(productName, product);

        // Compute the maximum current flow
        float totalResistance = (prop->r1 + prop->r2) * 1000.;
        float tolerance = prop->tolerancePercentage / 100.;
        float minResistance = (totalResistance * (1. - tolerance));
        float microVolts = MAX_ADC_VOLTAGE * 1000.;
        int uAmps = (int)(ceil(microVolts / minResistance));

        // Display the product values
        if (prop->r2 == 0)
            systemPrint("Using I2C instead                                    ");
        else
        {
            systemPrintf("%4.1f  ", prop->r1);
            systemPrintf("%4.1f  ", prop->r2);
            systemPrintf(" %4.1f%%   ", prop->tolerancePercentage);
            systemPrintf("%4d   ", upperThreshold[j]);
            systemPrintf("%4d   ", expectedValue[j]);
            systemPrintf("%4d  ", lowerThreshold[j]);
            systemPrintf("%4d ", upperThreshold[j] - lowerThreshold[j]);
            systemPrintf("%6d ", uAmps);
        }
        systemPrintf("%c", (prop->productVariant == productVariant) ? '*' : ' ');
        systemPrintf("%02d:%s\r\n", prop->productVariant, productName);
    }
}
