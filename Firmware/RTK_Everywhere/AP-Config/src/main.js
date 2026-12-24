var gateway = `ws://${window.location.hostname}:80/ws`;
var websocket;

window.addEventListener('load', onLoad);

function onLoad(event) {
    initWebSocket();
}

function initWebSocket() {
    websocket = new WebSocket(gateway);
    websocket.onmessage = function (msg) {
        parseIncoming(msg.data);
    };
}

function ge(e) {
    return document.getElementById(e);
}

var fixedLat = 0;
var fixedLong = 0;
var platformPrefix = "";
var facetFPGNSS = "";
var gnssHasFix = false;
var tiltOnline = false; // A tilt sensor is online: with tilt compensation the rate must stay at 5Hz or faster
var geodeticLat = 40.01;
var geodeticLon = -105.19;
var geodeticAlt = 1500.1;
var ecefX = -1280206.568;
var ecefY = -4716804.403;
var ecefZ = 4086665.484;
var lastFileName = "";
var fileNumber = 0;
var numberOfFilesSelected = 0;
var selectedFiles = "";
var showingFileList = false;
var obtainedMessageList = false;
var obtainedMessageListBase = false;
var showingMessageRTCMList = false;
var fileTableText = "";
var correctionText = "";
var messageText = "";
var lastMessageType = "";
var lastMessageTypeBase = "";

var savedMessageNames = [];
var savedMessageValues = [];
var savedCheckboxNames = [];
var savedCheckboxValues = [];

var recordsECEF = [];
var recordsGeodetic = [];
var fullPageUpdate = false;

var resetTimeout;
var sendDataTimeout;
var checkNewFirmwareTimeout;
var getNewFirmwareTimeout;
var firmwareUpdateCount = 0;

// One entry per correction source (CORR_NUM in settings.h). settingsDefaults.js is generated from settings.h.
// index.html needs a corrPrioButton for each source.
const numCorrectionsSources = CORRECTIONS_SOURCE_DEFAULT_ORDER.length;
var correctionsSourceNames = [];
var correctionsSourcePriorities = [];

// Note: if you add a new array here, add it to initializeArrays() too

// Must match CoordinateInputType in settings.h: the firmware sends coordinateInputType as this number
const CoordinateTypes = {
    COORDINATE_INPUT_TYPE_DD: 0, //Default DD.ddddddddd
    COORDINATE_INPUT_TYPE_DDMM: 1, //DDMM.mmmmm
    COORDINATE_INPUT_TYPE_DDDMM: 2, //DDDMM.mmmmm - longitude only
    COORDINATE_INPUT_TYPE_DD_MM: 3, //DD MM.mmmmm
    COORDINATE_INPUT_TYPE_DD_MM_DASH: 4, //DD-MM.mmmmm
    COORDINATE_INPUT_TYPE_DD_MM_SYMBOL: 5, //DD°MM.mmmmmmm'
    COORDINATE_INPUT_TYPE_DDMMSS: 6, //DDMMSS.ssssss
    COORDINATE_INPUT_TYPE_DD_MM_SS: 7, //DD MM SS.ssssss
    COORDINATE_INPUT_TYPE_DD_MM_SS_DASH: 8, //DD-MM-SS.ssssss
    COORDINATE_INPUT_TYPE_DD_MM_SS_SYMBOL: 9, //DD°MM'SS.ssssss"
    COORDINATE_INPUT_TYPE_DDMMSS_NO_DECIMAL: 10, //DDMMSS - No decimal
    COORDINATE_INPUT_TYPE_DD_MM_SS_NO_DECIMAL: 11, //DD MM SS - No decimal
    COORDINATE_INPUT_TYPE_DD_MM_SS_DASH_NO_DECIMAL: 12, //DD-MM-SS - No decimal
    COORDINATE_INPUT_TYPE_INVALID_UNKNOWN: 13,
}

var convertedCoordinate = 0.0;
var coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD;

var initialSettings = {};

var receivedSettings = [];

// Set by applyPlatformModel() as soon as the "platformModel" field arrives (see
// settingsDefaults.js). Used by showHideDivs() below so that a setting's wrapper div
// still shows correctly even when the ESP32 omitted that setting from the CSV because
// it's sitting at its default value.
var platformModel = "";

var divTables = {
    lg290pGnssSettings: ["useMSM7", "rtcmMinElev"],
    rtcmMinElevConfig: ["rtcmMinElev"],
    minElevConfig: ["minElev"],
    minCN0Config: ["minCN0"],
    logToSDCard: ["enableLogging"],
    shutdownNoChargeTimeoutMinutesCheckboxDetail: ["shutdownNoChargeTimeoutMinutes"],
    constellationSbas: ["constellation_SBAS"],
    constellationNavic: ["constellation_NavIC"],
    constellationGlonass: ["constellation_GLONASS"],
    loraConfig: ["enableLora"],
    loraSerialInteractionTimeoutConfig: ["loraSerialInteractionTimeout"],
    lg290pRtkDifferentialAgeConfig: ["lg290pRtkDifferentialAge"],
    lg290pRtkDifferentialSourceTypeConfig: ["lg290pRtkDifferentialSourceType"],
    lg290pRtkReliabilityLevelConfig: ["lg290pRtkReliabilityLevel"],
    dynamicModelSettings: ["dynamicModel"],
    rtcm1033Settings: ["rtcm1033AntennaDescriptor"],
    um980GnssSettings: ["enableMultipathMitigation", "um980FixedBaseLLHSubtractSeparation"],
    geoidSettings: ["enableCustomGeoidSeparation"],
};

function showHideDivs() {
    let len = receivedSettings.length;
    for (var key in divTables) {
        if (divTables.hasOwnProperty(key)) {
            var showMe = false;
            var settings = divTables[key];
            //console.log("key: " + key + ", settings: " + settings);
            for (let j = 0; j < settings.length; j++) {
                for (let i = 0; i < len; i++) {
                    if (receivedSettings[i] === settings[j]) {
                        showMe = true;
                    }
                }
                // A setting the ESP32 omitted (because it's at its default value) won't
                // be in receivedSettings above - fall back to the generated platform
                // table so the div still shows correctly on platforms that support it.
                if (typeof SETTINGS_DEFAULTS !== 'undefined' && SETTINGS_DEFAULTS[settings[j]] &&
                    SETTINGS_DEFAULTS[settings[j]].platforms.includes(platformModel)) {
                    showMe = true;
                }
            }
            if (showMe == true) {
                //console.log("showing: " + key);
                show(key);
            }
            else {
                hide(key);
            }
        }
    }
}

function initializeArrays() {
    // Initialize (empty) all existing arrays by setting their length to zero
    savedMessageNames.length = 0;
    savedMessageValues.length = 0;
    savedCheckboxNames.length = 0;
    savedCheckboxValues.length = 0;
    recordsECEF.length = 0;
    recordsGeodetic.length = 0;
    correctionsSourceNames.length = 0;
    correctionsSourcePriorities.length = 0;
    receivedSettings.length = 0;
    pairedPeerMacs.length = 0;

    // Seed corrections priorities with their firmware default (identity) order, since
    // the priority list UI is built entirely from received correctionsPriority_* CSV
    // entries with no static markup to fall back on - if the ESP32 omits all of them
    // (every priority is at default), this is what keeps the list correct instead of
    // empty. Any real entries that do arrive update these in place - see the
    // "correctionsPriority" branch in parseIncoming(). Defined in settingsDefaults.js.
    if (typeof CORRECTIONS_SOURCE_DEFAULT_ORDER !== 'undefined') {
        for (let i = 0; i < CORRECTIONS_SOURCE_DEFAULT_ORDER.length; i++) {
            correctionsSourceNames.push(CORRECTIONS_SOURCE_DEFAULT_ORDER[i]);
            correctionsSourcePriorities.push(i);
        }
    }

    // Pre-fill each profile label with its default "N: " (empty name) text. The ESP32
    // now omits an unused profile slot's profileXName entry entirely (see
    // createSettingsString() in menuCommands.ino), so without this the label would be
    // left showing whatever placeholder text is baked into index.html instead of the
    // correct empty-slot format.
    for (let i = 0; i < 8; i++) { // Must match MAX_PROFILE_COUNT in RTK_Everywhere.ino
        var profileLabel = ge("profile" + i + "Name");
        if (profileLabel)
            profileLabel.innerHTML = (i + 1) + ": ";
    }
}

// Runs as soon as the "platformModel" field arrives - always the first field in the
// dump, ahead of every other setting. Uses the generated SETTINGS_DEFAULTS table
// (src/settingsDefaults.js, built from settings.h by
// Firmware/Tools/generate_settings_defaults_js.py) to hide controls this platform
// doesn't support and pre-fill the rest with their firmware default, so that a
// setting the ESP32 omits from the CSV (because it's already at default) still shows
// the correct value. Runs before the rest of parseIncoming() so later, more specific
// per-platform handling (e.g. rebuilding dynamicModel's option list) still wins where
// both touch the same element.
function applyPlatformModel(model) {
    platformModel = model;

    if (typeof SETTINGS_DEFAULTS === 'undefined')
        return;

    for (const key in SETTINGS_DEFAULTS) {
        const entry = SETTINGS_DEFAULTS[key];
        const el = ge(key);
        if (!el)
            continue;

        const wrapper = el.closest('.form-check, .mb-2, .form-group') || el;
        const visible = entry.platforms.includes(model);
        wrapper.style.display = visible ? "" : "none";

        if (visible && entry.default !== null) {
            if (el.type == "checkbox" || el.type == "radio")
                el.checked = !!entry.default;
            else
                el.value = String(entry.default);
        }
    }
}

// Runs once the full settings dump has been parsed. applyPlatformModel() pre-fills
// defaults before any per-platform code runs, but several dropdowns (pppMode,
// radioPortBaud, dynamicModel, ...) have their option lists cleared and rebuilt
// afterwards by the platformPrefix / facetFPGNSS / gnssFirmwareVersionInt handlers.
// Assigning a value to a <select> that has no matching option is discarded, and
// rebuilding the list selects the first option, so a setting the ESP32 omitted
// (because it is at its default) would display as the first option ("Disabled")
// and be written back that way on the next save. Re-apply the default to every
// omitted dropdown now that its final option list exists.
function reapplyOmittedSelectDefaults() {
    if (typeof SETTINGS_DEFAULTS === 'undefined')
        return;

    for (const key in SETTINGS_DEFAULTS) {
        const entry = SETTINGS_DEFAULTS[key];
        if (entry.default === null || !entry.platforms.includes(platformModel))
            continue;
        if (receivedSettings.includes(key))
            continue; // The ESP32 sent the real value; leave it alone

        const el = ge(key);
        if (el && el.tagName == "SELECT")
            el.value = String(entry.default);
    }
}

function parseIncoming(msg) {
    //console.log("Incoming message: " + msg);

    var data = msg.split(',');
    var select, newOption;
    for (let x = 0; x < data.length - 1; x += 2) {
        var id = data[x];
        var val = data[x + 1];
        //console.log("id: " + id + ", val: " + val);
        receivedSettings.push(id);

        //Special commands
        if (id == "platformModel") {
            applyPlatformModel(val);
        }
        else if (id.includes("sdMounted")) {
            //Turn on/off SD area
            if (val == "false") {
                hide("fileManager");
            }
            else if (val == "true") {
                show("fileManager");
            }
        }
        else if (id == "productBrand") {
            if (val == "SparkFun")
                ge("pageLogo").src = "src/sparkfun_device_setup.png";
            else
                ge("pageLogo").src = "src/sparkpnt_device_setup.png";
        }
        else if (id == "platformPrefix") {
            platformPrefix = val;
            document.title = platformPrefix + " Setup";
            ge(id).innerHTML = val;
            initializeArrays();
            correctionText = "";

            if (platformPrefix == "EVK") {
                show("baseConfig");
                show("ethernetConfig");
                show("ntpConfig");
                show("portsConfig");
                show("externalPortOptions"); // RADIO terminals (ZED-F9P UART2)
                hide("dataPortOptions"); // UART1 is internal
                hide("beeperControl");
                show("measurementRateInput");
                hide("mosaicNMEAStreamDropdowns");
                show("surveyInSettings");

                show("useEnableExtCorrRadio");
                hide("enableNmeaOnRadioConfig"); // ZED UART2 is limited to RTCM

                ge("radioPortBaudLabel").innerHTML = "RADIO Terminals Baud Rate: ";
                setInfoText("radioPortBaudInfoText", "The baud rate of the RADIO screw terminals (ZED-F9P UART2), to match a user's choice of radio. Default: 57600bps");
                ge("enableExtCorrRadioLabel").innerHTML = "Enable Corrections on RADIO Terminals";
                setInfoText("enableExtCorrRadioInfoText", "Accept RTCM corrections from a radio connected to the RADIO screw terminals. This source is used when it is the highest-priority active source in Corrections Priorities. Default: Enabled");
            }

            else if (platformPrefix == "Facet X5") {
                //console.log("runng mosaic");
                show("baseConfig");
                hide("ethernetConfig");
                hide("ntpConfig");
                show("portsConfig");
                show("externalPortOptions");
                hide("beeperControl");
                hide("measurementRateInput");
                show("mosaicNMEAStreamDropdowns");
                show("surveyInSettings");

                show("useEnableExtCorrRadio");
                show("enableNmeaOnRadioConfig");
                show("dataPortOptions");
                show("dataPortChannelDropdown"); // Facet mosaic-X5 has a configurable DATA port

                select = ge("dynamicModel");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Static', '0');
                select.add(newOption, undefined);
                newOption = new Option('Quasistatic', '1');
                select.add(newOption, undefined);
                newOption = new Option('Pedestrian', '2');
                select.add(newOption, undefined);
                newOption = new Option('Automotive', '3');
                select.add(newOption, undefined);
                newOption = new Option('Race Car', '4');
                select.add(newOption, undefined);
                newOption = new Option('Heavy Machinery', '5');
                select.add(newOption, undefined);
                newOption = new Option('UAV', '6');
                select.add(newOption, undefined);
                newOption = new Option('Unlimited', '7');
                select.add(newOption, undefined);

                ge("messageRateInfoText").setAttribute('data-bs-original-title', 'The GNSS can output NMEA and RTCMv3 at different rates. For NMEA: select a stream for each message, and set an interval for each stream. For RTCMv3: set an interval for each message group, and enable individual messages.');
                ge("rtcmRateInfoText").setAttribute('data-bs-original-title', 'RTCM is transmitted by the base at a default of 1Hz for messages 1005, MSM4, and 0.1Hz for 1033. This can be lowered for radios with low bandwidth or tailored to transmit any/all RTCM messages. Limits: 0.1 to 600.');
                setInfoText("enableGnssToUsbSerialInfoText", "Output GNSS data (ie, NMEA and RTCM) on the mosaic-X5's own USB serial port. Status messages continue on the main USB serial port. Default: Disabled");
                ge("enableExtCorrRadioLabel").innerHTML = "Enable Corrections on RADIO Port";
                setInfoText("enableExtCorrRadioInfoText", "Accept RTCM corrections from a radio connected to the RADIO port. This source is used when it is the highest-priority active source in Corrections Priorities. Default: Enabled");
            }
            else if (platformPrefix == "Torch") {
                show("baseConfig");
                hide("ethernetConfig");
                hide("ntpConfig");
                show("portsConfig");

                // Torch: the USB serial path (through U18 to the CH342) is not reliable at 921600. With only
                // 115200 left, there is nothing to choose
                hide("usbSerialBaudDropdown");

                // No RADIO port on Torch
                // No DATA port on Torch
                hide("externalPortOptions");

                show("measurementRateInput");

                select = ge("dynamicModel");
                select.options.length = 0; // Clear previous options
                newOption = new Option('Survey', '0');
                select.add(newOption, undefined);
                newOption = new Option('UAV', '1');
                select.add(newOption, undefined);
                newOption = new Option('Automotive', '2');
                select.add(newOption, undefined);

                select = ge("pppMode");
                select.options.length = 0; // Clear previous options
                newOption = new Option('Disabled', '0');
                select.add(newOption, undefined);
                newOption = new Option('E6/HAS', '2');
                select.add(newOption, undefined);

                ge("rtcmRateInfoText").setAttribute('data-bs-original-title', 'RTCM is transmitted by the base at a default of 1Hz for messages 1005, 1074, 1084, 1094, 1124, and 0.1Hz for 1033. This can be lowered for radios with low bandwidth or tailored to transmit any/all RTCM messages. Limits: 0 to 20. Note: The measurement rate is overridden to 1Hz when in Base mode.');
            }
            else if (platformPrefix == "Postcard") {
                show("baseConfig");
                hide("ethernetConfig");
                hide("ntpConfig");
                show("portsConfig");
                show("externalPortOptions");

                hide("beeperControl");

                show("measurementRateInput");
                hide("mosaicNMEAStreamDropdowns");
                show("surveyInSettings");
                show("useEnableExtCorrRadio");
                show("enableNmeaOnRadioConfig");
                show("dataPortOptions");

                // Postcard: RADIO is the locking JST connector (LG290P UART3). DATA is the second USB serial port
                // (LG290P UART1)
                setInfoText("dataPortBaudInfoText", "The baud rate of the GNSS USB serial port (the second serial port the Postcard shows over USB). Default: 230400bps");
                ge("enableExtCorrRadioLabel").innerHTML = "Enable Corrections on RADIO Port";
                setInfoText("enableExtCorrRadioInfoText", "Accept RTCM corrections from a radio connected to the RADIO connector. This source is used when it is the highest-priority active source in Corrections Priorities. Default: Enabled (Disabled with LG290P firmware older than v2.01)");
                setInfoText("enableNmeaOnRadioInfoText", "Send NMEA sentences out the RADIO connector. Turn this off to send only RTCM (in Base mode), reducing traffic to low-bandwidth radios. Default: Enabled");

                ge("rtcmRateInfoText").setAttribute('data-bs-original-title', 'RTCM is transmitted by the base at a default of 1Hz for messages 1005, 1074, 1084, 1094, 1114, 1124, 1134. This can be lowered for radios with low bandwidth or tailored to transmit any/all RTCM messages. Limits: 0 to 20. Note: The measurement rate is overridden to 1Hz when in Base mode.');

                select = ge("pppMode");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Disabled', '0');
                select.add(newOption, undefined);
                newOption = new Option('B2b PPP', '1');
                select.add(newOption, undefined);
                newOption = new Option('E6/HAS', '2');
                select.add(newOption, undefined);
                newOption = new Option('Auto', '255');
                select.add(newOption, undefined);

                select = ge("radioPortBaud");
                select.options.length = 0; //Remove all from list
                newOption = new Option('9600', '9600');
                select.add(newOption, undefined);
                newOption = new Option('57600', '57600');
                select.add(newOption, undefined);
                newOption = new Option('115200', '115200');
                select.add(newOption, undefined);
                newOption = new Option('230400', '230400');
                select.add(newOption, undefined);
                newOption = new Option('460800', '460800');
                select.add(newOption, undefined);
                newOption = new Option('921600', '921600');
                select.add(newOption, undefined);
                select.value = '57600'; // Firmware default; ESP32 omits this field from the CSV when unchanged

                select = ge("dataPortBaud");
                select.options.length = 0; //Remove all from list
                newOption = new Option('9600', '9600');
                select.add(newOption, undefined);
                newOption = new Option('115200', '115200');
                select.add(newOption, undefined);
                newOption = new Option('230400', '230400');
                select.add(newOption, undefined);
                newOption = new Option('460800', '460800');
                select.add(newOption, undefined);
                newOption = new Option('921600', '921600');
                select.add(newOption, undefined);
                select.value = '230400'; // Firmware default; ESP32 omits this field from the CSV when unchanged

                // nav mode - added at firmware v2.01
                select = ge("dynamicModel");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Normal', '0');
                select.add(newOption, undefined);
                newOption = new Option('Dynamic', '5');
                select.add(newOption, undefined);
                newOption = new Option('Mower', '11');
                select.add(newOption, undefined);
                newOption = new Option('Agriculture', '14');
                select.add(newOption, undefined);
            }
            else if (platformPrefix == "TX2") {
                show("baseConfig");
                hide("ethernetConfig");
                hide("ntpConfig");
                show("portsConfig");

                // No RADIO port on Torch X2
                // No DATA port on Torch X2
                hide("externalPortOptions");

                show("measurementRateInput");

                hide("mosaicNMEAStreamDropdowns");
                show("surveyInSettings");

                hide("useEnableExtCorrRadio"); //No External Radio connector on Torch X2
                hide("enableNmeaOnRadioConfig");

                ge("rtcmRateInfoText").setAttribute('data-bs-original-title', 'RTCM is transmitted by the base at a default of 1Hz for messages 1005, 1074, 1084, 1094, 1124, and 0.1Hz for 1033. This can be lowered for radios with low bandwidth or tailored to transmit any/all RTCM messages. Limits: 0 to 20. Note: The measurement rate is overridden to 1Hz when in Base mode.');

                select = ge("pppMode");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Disabled', '0');
                select.add(newOption, undefined);
                newOption = new Option('B2b PPP', '1');
                select.add(newOption, undefined);
                newOption = new Option('E6/HAS', '2');
                select.add(newOption, undefined);
                newOption = new Option('Auto', '255');
                select.add(newOption, undefined);

                // nav mode - added at firmware v2.01
                select = ge("dynamicModel");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Normal', '0');
                select.add(newOption, undefined);
                newOption = new Option('Dynamic', '5');
                select.add(newOption, undefined);
                newOption = new Option('Mower', '11');
                select.add(newOption, undefined);
                newOption = new Option('Agriculture', '14');
                select.add(newOption, undefined);
            }
        }
        else if (id == "facetFPGNSS") {
            facetFPGNSS = val;

            if (facetFPGNSS == "Mosaic-X5") {
                show("baseConfig");
                hide("ethernetConfig");
                hide("ntpConfig");
                show("portsConfig");
                show("externalPortOptions");
                show("beeperControl");
                hide("measurementRateInput");
                show("mosaicNMEAStreamDropdowns");
                show("surveyInSettings");

                show("useEnableExtCorrRadio");
                show("enableNmeaOnRadioConfig");

                select = ge("dynamicModel");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Static', '0');
                select.add(newOption, undefined);
                newOption = new Option('Quasistatic', '1');
                select.add(newOption, undefined);
                newOption = new Option('Pedestrian', '2');
                select.add(newOption, undefined);
                newOption = new Option('Automotive', '3');
                select.add(newOption, undefined);
                newOption = new Option('Race Car', '4');
                select.add(newOption, undefined);
                newOption = new Option('Heavy Machinery', '5');
                select.add(newOption, undefined);
                newOption = new Option('UAV', '6');
                select.add(newOption, undefined);
                newOption = new Option('Unlimited', '7');
                select.add(newOption, undefined);

                ge("messageRateInfoText").setAttribute('data-bs-original-title', 'The GNSS can output NMEA and RTCMv3 at different rates. For NMEA: select a stream for each message, and set an interval for each stream. For RTCMv3: set an interval for each message group, and enable individual messages.');
                ge("rtcmRateInfoText").setAttribute('data-bs-original-title', 'RTCM is transmitted by the base at a default of 1Hz for messages 1005, MSM4, and 0.1Hz for 1033. This can be lowered for radios with low bandwidth or tailored to transmit any/all RTCM messages. Limits: 0.1 to 600.');
                setInfoText("enableExtCorrRadioInfoText", "Accept RTCM corrections from a radio connected to the RADIO port. This source is used when it is the highest-priority active source in Corrections Priorities. Default: Enabled");

            }
            else if (facetFPGNSS == "LG290P") {
                show("baseConfig");
                hide("ethernetConfig");
                hide("ntpConfig");
                show("portsConfig");
                show("externalPortOptions");

                show("beeperControl");

                show("measurementRateInput");
                hide("mosaicNMEAStreamDropdowns");
                show("surveyInSettings");
                show("useEnableExtCorrRadio");
                show("enableNmeaOnRadioConfig");

                ge("rtcmRateInfoText").setAttribute('data-bs-original-title', 'RTCM is transmitted by the base at a default of 1Hz for messages 1005, 1074, 1084, 1094, 1114, 1124, 1134. This can be lowered for radios with low bandwidth or tailored to transmit any/all RTCM messages. Limits: 0 to 20. Note: The measurement rate is overridden to 1Hz when in Base mode.');

                select = ge("pppMode");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Disabled', '0');
                select.add(newOption, undefined);
                newOption = new Option('B2b PPP', '1');
                select.add(newOption, undefined);
                newOption = new Option('E6/HAS', '2');
                select.add(newOption, undefined);
                newOption = new Option('Auto', '255');
                select.add(newOption, undefined);

                select = ge("radioPortBaud");
                select.options.length = 0; //Remove all from list
                newOption = new Option('9600', '9600');
                select.add(newOption, undefined);
                newOption = new Option('57600', '57600');
                select.add(newOption, undefined);
                newOption = new Option('115200', '115200');
                select.add(newOption, undefined);
                newOption = new Option('230400', '230400');
                select.add(newOption, undefined);
                newOption = new Option('460800', '460800');
                select.add(newOption, undefined);
                newOption = new Option('921600', '921600');
                select.add(newOption, undefined);
                select.value = '57600'; // Firmware default; ESP32 omits this field from the CSV when unchanged

                select = ge("dataPortBaud");
                select.options.length = 0; //Remove all from list
                newOption = new Option('9600', '9600');
                select.add(newOption, undefined);
                newOption = new Option('115200', '115200');
                select.add(newOption, undefined);
                newOption = new Option('230400', '230400');
                select.add(newOption, undefined);
                newOption = new Option('460800', '460800');
                select.add(newOption, undefined);
                newOption = new Option('921600', '921600');
                select.add(newOption, undefined);
                select.value = '230400'; // Firmware default; ESP32 omits this field from the CSV when unchanged

                // nav mode - added at firmware v2.01
                select = ge("dynamicModel");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Normal', '0');
                select.add(newOption, undefined);
                newOption = new Option('Dynamic', '5');
                select.add(newOption, undefined);
                newOption = new Option('Mower', '11');
                select.add(newOption, undefined);
                newOption = new Option('Agriculture', '14');
                select.add(newOption, undefined);
            }
            else if (facetFPGNSS.substring(0, 3) == "ZED") {
                show("baseConfig");
                hide("ethernetConfig");
                hide("ntpConfig");
                show("portsConfig");
                show("externalPortOptions");

                show("beeperControl");

                show("measurementRateInput");
                hide("mosaicNMEAStreamDropdowns");
                show("surveyInSettings");
                show("useEnableExtCorrRadio");
                hide("enableNmeaOnRadioConfig"); // ZED UART2 is limited to RTCM
            }

            // Facet FP: the Radio Port setting is the DATA connector. The Data Port setting is a GNSS UART with no
            // connector. The EXT connector (RS232) carries the serial console when enabled.
            ge("radioPortBaudLabel").innerHTML = "DATA Port Baud Rate: ";
            ge("enableExtCorrRadioLabel").innerHTML = "Enable Corrections on DATA Port";
            ge("enableNmeaOnRadioLabel").innerHTML = "Enable NMEA output on DATA Port";
            ge("enableGnssToUsbSerialLabel").innerHTML = "Enable GNSS output over USB or EXT";
            if (facetFPGNSS == "Mosaic-X5") {
                // RINEX is logged by the mosaic-X5 to its own internal microSD card
                ge("enableLoggingRINEXLabel").innerHTML = "Enable RINEX Logging to Internal microSD";
                setInfoText("enableLoggingRINEXInfoText", "Log RINEX observation files to the mosaic-X5's internal microSD card (not the removable card), for post-processing (PPK) or submitting to a service such as OPUS. Choose the observation interval and how long each file covers. Default: Disabled");

                // The mosaic-X5 outputs GNSS data on its own USB port. The ESP32 forwards it to the EXT connector.
                setInfoText("enableGnssToUsbSerialInfoText", "Output GNSS data (ie, NMEA and RTCM) on the mosaic-X5's own USB serial port. When 'Enable Serial Console on EXT' is on, it is also sent over the EXT connector instead of status messages. Default: Disabled");
            }
            else {
                setInfoText("enableGnssToUsbSerialInfoText", "Output GNSS data (ie, NMEA and RTCM) over the selected connection (USB, or EXT when 'Enable Serial Console on EXT' is on) instead of status messages. Default: Disabled");
            }
            setInfoText("radioPortBaudInfoText", "The baud rate of the DATA connector (JST, 3.3V TTL serial) under the microSD cover. The DATA connector is disconnected while LoRa is enabled. Default: 57600bps");
            hide("dataPortBaudDropdown");
            hide("dataPortOptions"); // No connector for the Data Port setting
            setInfoText("enableExtCorrRadioInfoText", "Accept RTCM corrections from a radio or other device connected to the DATA connector. This source is used when it is the highest-priority active source in Corrections Priorities. The DATA connector is disconnected while LoRa is enabled. Default: Enabled"
                + ((facetFPGNSS == "LG290P") ? " (Disabled with LG290P firmware older than v2.01)" : ""));
            setInfoText("enableNmeaOnRadioInfoText", "Send NMEA sentences out the DATA connector. Turn this off to send only RTCM (in Base mode), reducing traffic to low-bandwidth radios. NMEA is never sent here while LoRa is enabled. Default: Enabled");
            show("extPortConfig");
        }
        else if (id.includes("gnssFirmwareVersionInt")) {
            // Default C/N0 depends on the GNSS receiver: 10 dBHz on the UM980 and LG290P, 6 dBHz otherwise
            if ((platformPrefix == "Torch") || (platformPrefix == "TX2") || (platformPrefix == "Postcard") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P")))
                setInfoText("minCN0InfoText", "Minimum satellite signal level to be used in a fix. Default: 10dBHz");
            else
                setInfoText("minCN0InfoText", "Minimum satellite signal level to be used in a fix. Default: 6dBHz");

            //Modify settings due to firmware limitations
            if ((platformPrefix == "EVK") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS.substring(0, 3) == "ZED"))) {
                select = ge("dynamicModel");
                select.options.length = 0; //Remove all from list
                newOption = new Option('Portable', '0');
                select.add(newOption, undefined);
                newOption = new Option('Stationary', '2');
                select.add(newOption, undefined);
                newOption = new Option('Pedestrian', '3');
                select.add(newOption, undefined);
                newOption = new Option('Automotive', '4');
                select.add(newOption, undefined);
                newOption = new Option('Sea', '5');
                select.add(newOption, undefined);
                newOption = new Option('Airborne 1g', '6');
                select.add(newOption, undefined);
                newOption = new Option('Airborne 2g', '7');
                select.add(newOption, undefined);
                newOption = new Option('Airborne 4g', '8');
                select.add(newOption, undefined);
                newOption = new Option('Wrist', '9');
                select.add(newOption, undefined);
                newOption = new Option('Bike', '10');
                select.add(newOption, undefined);

                if (platformPrefix == "EVK") {
                    //Mower and E-Scooter supported on EVK HPG 1.21 and above
                    if (val >= 121) {
                        select = ge("dynamicModel");
                        newOption = new Option('Mower', '11');
                        select.add(newOption, undefined);
                        newOption = new Option('E-Scooter', '12');
                        select.add(newOption, undefined);
                    }
                }

                if (((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS.substring(0, 3) == "ZED"))) {
                    // Mower supported on X20P HPG 2.02 and above
                    if (val >= 202) {
                        select = ge("dynamicModel");
                        newOption = new Option('Mower', '11');
                        select.add(newOption, undefined);
                    }
                }
            }

            // LG290P firmware v2.1 required for PPP service
            if ((platformPrefix == "TX2") || (platformPrefix == "Postcard") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
                if (val >= 201) {
                    show("pppSettings");
                    show("pppServiceSettings");
                }
            }

            // UM980 firmware 11833 and above required for PPP service
            if ((platformPrefix == "Torch")) {
                if (val >= 11833) {
                    show("pppSettings");
                    hide("pppServiceSettings"); // No sub settings available on UM980
                }
            }

            // ZED-X20P firmware 2.10 and above required for Galileo HAS
            if ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "ZED-X20P")) {
                if (val >= 210) {
                    show("pppSettings");
                    hide("pppServiceSettings"); // No sub settings available on ZED-X20P

                    select = ge("pppMode");
                    select.options.length = 0; //Remove all from list
                    newOption = new Option('Disabled', '0');
                    select.add(newOption, undefined);
                    newOption = new Option('E6/HAS', '2');
                    select.add(newOption, undefined);
                }
            }
        }
        //Strings generated by RTK unit
        else if (id.includes("sdFreeSpace")
            || id.includes("sdSize")
            || id.includes("espFirmwareVersion")
            || id.includes("gnssFirmwareVersion")
            || id.includes("profile0Name")
            || id.includes("profile1Name")
            || id.includes("profile2Name")
            || id.includes("profile3Name")
            || id.includes("profile4Name")
            || id.includes("profile5Name")
            || id.includes("profile6Name")
            || id.includes("profile7Name")
            || id.includes("radioMAC")
            || id.includes("deviceBTID")
            || id.includes("tcpServerPaired")
            || id.includes("logFileName")
            || id.includes("batteryPercent")
        ) {
            ge(id).innerHTML = val;
        }
        else if (id == "profileName") {
            // We don't do anything with the currently running profile name
            // Watch out for id.includes("profileName") because it will also match profileNameSelected
        }

        // Catch the last setting
        else if (id.includes("lastSetting")) {
            // This is the last thing received so now update the page
            fullPageUpdate = true;
        }

        else if (id.includes("confirmReset")) {
            resetComplete();
        }
        else if (id.includes("confirmFactoryReset")) {
            factoryResetComplete();
        }
        else if (id.includes("confirmDataReceipt")) {
            confirmDataReceipt();
        }

        else if (id.includes("profileNumber")) {
            if (currentProfileNumber != val)
                invalidateMessageRateMenus();

            currentProfileNumber = val;
            $("input[name=profileRadio][value=" + currentProfileNumber + "]").prop('checked', true);
        }
        else if (id.includes("firmwareUploadComplete")) {
            firmwareUploadComplete();
        }
        else if (id.includes("firmwareUpdateComplete")) {
            firmwareUpdateComplete();
        }
        else if (id.includes("firmwareUpdateFailed")) {
            firmwareUpdateFailed(val);
        }
        else if (id.includes("firmwareUploadStatus")) {
            firmwareUploadStatus(val);
        }
        else if (id.includes("geodeticLat")) {
            geodeticLat = val;
            ge(id).innerHTML = val;
        }
        else if (id.includes("geodeticLon")) {
            geodeticLon = val;
            ge(id).innerHTML = val;
        }
        else if (id.includes("geodeticAlt")) {
            geodeticAlt = val;
            ge(id).innerHTML = val;
        }
        else if (id.includes("ecefX")) {
            ecefX = val;
            ge(id).innerHTML = val;
        }
        else if (id.includes("ecefY")) {
            ecefY = val;
            ge(id).innerHTML = val;
        }
        else if (id.includes("ecefZ")) {
            ecefZ = val;
            ge(id).innerHTML = val;
        }
        else if (id == "gnssSolution") {
            ge(id).innerHTML = val;
            // Green: RTK Fix, yellow: RTK Float or PPP Converged, red: anything less
            var dotColor = "#dc3545";
            if (val == "RTK Fix")
                dotColor = "#28a745";
            else if ((val == "RTK Float") || (val == "PPP Converged"))
                dotColor = "#ffc107";
            ge("gnssSolutionDot").style.backgroundColor = dotColor;
            gnssHasFix = (val != "No Fix");
            ge("baseAssistButton").disabled = !gnssHasFix;
        }
        else if (id == "gnssHorizontalAccuracy") {
            ge(id).innerHTML = gnssHasFix ? val : "-";
        }
        else if (id == "baseAssistFailed") {
            baseAssistFailed();
        }
        else if (id.includes("espnowPeerCount")) {
            if (val > 0)
                show("forgetRadiosSection");
            else
                pairedPeerMacs.length = 0; // All peers forgotten - clear any stale entries
            renderPairedPeerMacs();
        }
        else if (id.includes("espnowPeer_")) {
            if (val[0] != "0" && val[1] != "0") {
                // Index into pairedPeerMacs by slot so a re-send (the periodic Web Config
                // update re-transmits every paired peer each time) updates in place rather
                // than appending a duplicate, and so peers received out of order relative to
                // espnowPeerCount above still render without leaving the static "None"
                // placeholder concatenated with a real MAC address.
                var slot = parseInt(id.substring("espnowPeer_".length), 10);
                pairedPeerMacs[slot] = val;
                show("forgetRadiosSection");
                renderPairedPeerMacs();
                pairingSucceeded(); // No-op unless a pairing attempt from this page is in progress
            }
        }
        else if (id.includes("stationECEF")) {
            recordsECEF.push(val);
        }
        else if (id.includes("stationGeodetic")) {
            recordsGeodetic.push(val);
        }
        else if (id.includes("fmName")) {
            lastFileName = val;
        }
        else if (id.includes("fmSize")) {
            fileTableText += "<tr align='left'>";
            fileTableText += "<td>" + lastFileName + "</td>";
            fileTableText += "<td>" + val + "</td>";
            fileTableText += "<td><input type='checkbox' id='" + lastFileName + "' name='fileID' class='form-check-input fileManagerCheck'></td>";
            fileTableText += "</tr>";
        }
        else if (id.includes("fmNext")) {
            sendFile();
        }
        else if (id.includes("ubxMessageRate")) { // ubxMessageRate_NMEA_DTM ubxMessageRateBase_RTCM_1005
            var messageName = id;
            var messageRate = val;
            var messageNameLabel = "";

            var messageData = messageName.split('_');
            if (messageData.length >= 3) {
                var messageType = messageData[1]; // ubxMessageRate_NMEA_DTM = NMEA
                if (lastMessageType != messageType) {
                    lastMessageType = messageType;
                    messageText += "<hr>";
                }

                messageNameLabel = messageData[1] + "_" + messageData[2]; // ubxMessageRateBase_RTCM_1005 = RTCM_1005
                if (messageData.length == 4) {
                    messageNameLabel = messageData[1] + "_" + messageData[2] + "_" + messageData[3]; // ubxMessageRate_RTCM_4072_0 = RTCM_4072_0
                }
            }

            messageText += "<div class='form-group row' id='msg" + messageName + "'>";
            messageText += "<label for='" + messageName + "' class='col-sm-4 col-6 col-form-label'>" + messageNameLabel + ":</label>";
            messageText += "<div class='col-sm-4 col-4'><input type='number' class='form-control'";
            messageText += " id='" + messageName + "' value='" + messageRate + "'>";
            messageText += "<p id='" + messageName + "Error' class='inlineError'></p>";
            messageText += "</div></div>";

            // Add this rate to initialSettings - if it has not been added before
            addInitialSetting(id, val);
        }
        else if (id.includes("messageRatePQTM")) {
            // messageRatePQTM_*
            var messageName = id;
            var messageRate = val;
            var messageNameLabel = "";

            var messageData = messageName.split('_');
            messageNameLabel = messageData[1];

            messageText += "<div class='form-group row' id='msg" + messageName + "'>";
            messageText += "<label for='" + messageName + "' class='col-sm-4 col-6 col-form-label'>" + messageNameLabel + ":</label>";
            messageText += "<div class='col-sm-4 col-4'><input type='number' class='form-control'";
            messageText += " id='" + messageName + "' value='" + messageRate + "'>";
            messageText += "<p id='" + messageName + "Error' class='inlineError'></p>";
            messageText += "</div></div>";

            // Add to initialSettings - if it has not been added before. Val will be "true" / "false"
            addInitialSetting(id, val);
        }
        else if (id.includes("messageRate") || id.includes("messageIntervalRTCM")) {
            // messageRateNMEA_GPDTM
            // messageRateRTCMRover_RTCM1001
            // messageRatesRTCMBase_RTCM1001
            // messageIntervalRTCMRover_RTCM1230
            // messageIntervalRTCMBase_RTCM1230
            var messageName = id;
            var messageNameLabel = "";
            var qualifier = "";
            if (id.includes("messageIntervalRTCM")) {
                qualifier = " interval"
            }

            var messageData = messageName.split('_');
            messageNameLabel = messageData[1];

            messageText += "<div class='form-group row' id='msg" + messageName + "'>";
            messageText += "<label for='" + messageName + "' class='col-sm-4 col-6 col-form-label'>" + messageNameLabel + qualifier + ":</label>";
            messageText += "<div class='col-sm-4 col-4'><input type='number'";
            messageText += getDecimalPlacesStep(val);
            messageText += " class='form-control'";
            messageText += " id='" + messageName + "' value='" + val + "'>";
            messageText += "<p id='" + messageName + "Error' class='inlineError'></p>";
            messageText += "</div></div>";

            // Add this rate to initialSettings - if it has not been added before
            addInitialSetting(id, val);
        }
        else if (id.includes("messageStreamNMEA")) {
            // messageStreamNMEA_GGA
            var messageName = id;
            var messageNameLabel = "";

            var messageData = messageName.split('_');
            messageNameLabel = messageData[1];

            messageText += "<div id='msg" + messageName + "'>";
            messageText += "<label for='" + messageName + "' class='col-sm-4 col-6 col-form-label'>" + messageNameLabel + ":</label>";
            messageText += "<select name='" + messageName + "' id='" + messageName + "' class='form-dropdown mb-2'>";
            messageText += "<option value='0'>Off</option>";
            messageText += "<option value='1'>Stream1</option>";
            messageText += "<option value='2'>Stream2</option>";
            messageText += "</select>";
            messageText += "</div>";

            // Save the name and value as we can't set the value yet. messageText has not yet been added to innerHTML
            savedMessageNames.push(messageName);
            savedMessageValues.push(val);

            // Add this to initialSettings - if it has not been added before
            addInitialSetting(id, val);
        }
        else if (id.includes("messageEnabledRTCM")) {
            // messageEnabledRTCMRover_RTCM1230
            // messageEnabledRTCMBase_RTCM1230
            var messageName = id;
            var messageNameLabel = "";

            var messageData = messageName.split('_');
            messageNameLabel = messageData[1];

            messageText += "<div class='form-check mt-3'>";
            messageText += "<label class='form-check-label' for='" + messageName + "'>Enable " + messageNameLabel + "</label>";
            messageText += "<input class='form-check-input' type='checkbox' id='" + messageName + "'>";
            messageText += "</div>";

            // Save the name and value as we can't set 'checked' yet. messageText has not yet been added to innerHTML
            savedCheckboxNames.push(messageName);
            savedCheckboxValues.push(val);

            // Add this to initialSettings - if it has not been added before
            addInitialSetting(id, val);
        }
        else if (id.includes("correctionsPriority")) {
            var correctionName = id;
            var correctionPriority = parseInt(val);
            var correctionData = correctionName.split('_');
            var correctionNameLabel = correctionData[1];

            // initializeArrays() may have already pre-seeded these with the default
            // order (see CORRECTIONS_SOURCE_DEFAULT_ORDER) - update that entry in
            // place rather than appending, so a received priority always wins over
            // the pre-seeded default for the same source.
            var existingIndex = correctionsSourceNames.indexOf(correctionNameLabel);
            if (existingIndex >= 0) {
                correctionsSourcePriorities[existingIndex] = correctionPriority;
            }
            else if (correctionsSourceNames.length < numCorrectionsSources) {
                correctionsSourceNames.push(correctionNameLabel);
                correctionsSourcePriorities.push(correctionPriority);
            }
            else {
                console.log("Too many corrections sources: ", correctionsSourceNames.length);
            }
        }
        else if (id.includes("checkingNewFirmware")) {
            checkingNewFirmware();
        }
        else if (id.includes("wifiScanResults")) {
            wifiScanResults(val);
        }
        else if (id.includes("wifiScanError")) {
            wifiScanError(val);
        }
        else if (id.includes("geoidLookupStarted")) {
            showMsg('geoidLookupMsg', "Looking up the geoid separation", false);
        }
        else if (id.includes("geoidLookupResult")) {
            geoidLookupResult(val);
        }
        else if (id.includes("geoidLookupError")) {
            geoidLookupError(val);
        }
        else if (id.includes("newSubsystemFirmware")) {
            newSubsystemFirmware(val);
        }
        else if (id.includes("gettingNewFirmware")) {
            gettingNewFirmware(val);
        }
        else if (id == "firmwareSecondsLeft") {
            firmwareSecondsLeft = Number(val);
        }
        else if (id.includes("espOtaFirmwareStatus")) {
            espOtaFirmwareStatus(val);
        }
        else if (id.includes("gnssOtaFirmwareStatus")) {
            gnssOtaFirmwareStatus(val);
        }
        else if (id.includes("loraOtaFirmwareStatus")) {
            loraOtaFirmwareStatus(val);
        }
        else if (id.includes("imuOtaFirmwareStatus")) {
            imuOtaFirmwareStatus(val);
        }
        else if (id.includes("batteryIconFileName")) {
            ge("batteryIconFileName").src = val;
        }
        else if (id.includes("coordinateInputType")) {
            coordinateInputType = val;
        }
        else if (id.includes("fixedLat")) {
            fixedLat = val;
        }
        else if (id.includes("fixedLong")) {
            fixedLong = val;
        }
        else if (id.includes("rebootMinutes")) {
            if (val > 0) {
                ge("rebootMinutes").value = val;
                ge("enableAutoReset").checked = true;
                show("enableAutomaticResetDetails");
            }
            else {
                ge("rebootMinutes").value = 0;
                ge("enableAutoReset").checked = false;
                hide("enableAutomaticResetDetails");
            }
        }
        else if (id.includes("shutdownNoChargeTimeoutMinutes")) {
            if (val > 0) {
                ge("shutdownNoChargeTimeoutMinutes").value = val;
                ge("shutdownNoChargeTimeoutMinutesCheckbox").checked = true;
                show("shutdownNoChargeTimeoutMinutesDetails");
            }
            else {
                ge("shutdownNoChargeTimeoutMinutes").value = 0;
                ge("shutdownNoChargeTimeoutMinutesCheckbox").checked = false;
                hide("shutdownNoChargeTimeoutMinutesDetails");
            }
        }
        else if (id.includes("imuFirmwareVersionStr")) {
            ge("imuFirmwareVersionStr").innerHTML = val;
            show("imuFirmwareVersionStrPresent");
        }
        else if (id.includes("loraFirmwareVersionStr")) {
            ge("loraFirmwareVersionStr").innerHTML = val;
            show("loraFirmwareVersionStrPresent");
        }

        //Convert incoming mm to local meters
        else if (id.includes("antennaHeight")) {
            ge("antennaHeightM").value = val / 1000.0;
        }

        //enableExtCorrRadio should be bool but is sent as uint8_t because it _could_ be 254
        else if (id.includes("enableExtCorrRadio")) {
            if (val == 0) {
                ge(id).checked = false;
            }
            else {
                ge(id).checked = true;
            }
        }

        // System message rates: show only the messages this platform supports
        else if (id.startsWith("systemMessageRate_")) {
            ge(id).value = val;
            show("systemMessageRow_" + id.split('_')[1]);
            show("systemMessagesConfig");
        }

        // enableTiltCompensation is sent for all FP models, even without a tilt sensor. hasTilt is sent only when a tilt sensor was found.
        else if (id.includes("hasTilt")) {
            show("tiltConfig");
            show("beeperTiltOption");
        }
        else if (id.includes("tiltOnline")) {
            tiltOnline = true;
        }

        // TCP server TLS needs PSRAM. Show its check box only on devices that have it.
        else if (id.includes("hasPsram")) {
            show("tcpServerTlsConfig");
        }

        // PointPerfect configuration has been removed from the Web Config interface. It will be restored if u-blox offers
        // the global corrections network.
        else if (id.includes("pointPerfectService")) {
            // Do nothing
        }

        //Check boxes / radio buttons
        else if (val == "true") {
            try {
                ge(id).checked = true;
            } catch (error) {
                console.log("Set True issue with ID: " + id);
            }
        }
        else if (val == "false") {
            try {
                ge(id).checked = false;
            } catch (error) {
                console.log("Set False issue with ID: " + id);
            }
        }

        //All regular input boxes and values
        else {
            try {
                ge(id).value = val;
            } catch (error) {
                console.log("Issue with ID: " + id);
            }
        }
    }
    //console.log("Settings loaded");

    //Don't update if all we received was coordinate info
    if (fullPageUpdate == true) {
        fullPageUpdate = false;

        // Must run before the change events below so they see the correct dropdown values
        reapplyOmittedSelectDefaults();

        //Force element updates
        ge("measurementRateHz").dispatchEvent(new CustomEvent('change'));
        ge("measurementRateSec").dispatchEvent(new CustomEvent('change'));
        ge("baseTypeSurveyIn").dispatchEvent(new CustomEvent('change'));
        ge("baseTypeFixed").dispatchEvent(new CustomEvent('change'));
        ge("fixedBaseCoordinateTypeECEF").dispatchEvent(new CustomEvent('change'));
        ge("fixedBaseCoordinateTypeGeo").dispatchEvent(new CustomEvent('change'));
        ge("enableNtripServer").dispatchEvent(new CustomEvent('change'));
        ge("enableNtripClient").dispatchEvent(new CustomEvent('change'));
        ge("dataPortChannel").dispatchEvent(new CustomEvent('change'));
        ge("enableExternalPulse").dispatchEvent(new CustomEvent('change'));
        ge("enableTiltCompensation").dispatchEvent(new CustomEvent('change'));
        ge("enableBaseMotionGuard").dispatchEvent(new CustomEvent('change'));
        ge("enableBeeper").dispatchEvent(new CustomEvent('change'));
        ge("enableExternalHardwareEventLogging").dispatchEvent(new CustomEvent('change'));
        ge("enableEspNow").dispatchEvent(new CustomEvent('change'));
        ge("enableLora").dispatchEvent(new CustomEvent('change'));
        ge("antennaPhaseCenter").dispatchEvent(new CustomEvent('change')); // Covers antennaHeightM too
        ge("enableLogging").dispatchEvent(new CustomEvent('change'));
        ge("enableLoggingRINEX").dispatchEvent(new CustomEvent('change'));
        ge("enableARPLogging").dispatchEvent(new CustomEvent('change'));
        ge("enableAutoFirmwareUpdate").dispatchEvent(new CustomEvent('change'));
        ge("enableAutoReset").dispatchEvent(new CustomEvent('change'));
        ge("enableCustomGeoidSeparation").dispatchEvent(new CustomEvent('change'));

        updateECEFList();
        updateGeodeticList();
        updatePppSettings();
        tcpClientBoxes();
        tcpServerBoxes();
        udpBoxes();
        dhcpEthernet();
        updateLatLong();
        updateCorrectionsPriorities();

        // Create copy of settings, send only changes when 'Save Configuration' is pressed
        saveInitialSettings();

        // Show / hide divs based on received settings
        showHideDivs();

        // Because we are loading the full page (possibly due to a profile change), clear the "Save Configuration" success message
        clearSuccess('saveBtn');

        // Don't erase 'Loading. Please wait...' until we have received all settings and updated the page.
        ge("profileChangeMessage").innerHTML = '';
        ge("profileActionMsg").innerHTML = '';
    }
}

// Save the current state of settings
function saveInitialSettings() {
    initialSettings = {}; // Clear previous settings

    // Save input boxes and dropdowns
    var clsElements = document.querySelectorAll(".form-control, .form-dropdown");
    for (let x = 0; x < clsElements.length; x++) {
        initialSettings[clsElements[x].id] = clsElements[x].value;
    }

    // Save checkboxes and radio buttons
    clsElements = document.querySelectorAll(".form-check-input:not(.fileManagerCheck), .form-radio");
    for (let x = 0; x < clsElements.length; x++) {
        // Store boolean values for easy comparison
        initialSettings[clsElements[x].id] = clsElements[x].checked.toString();
    }

    // Save corrections priorities
    for (let x = 0; x < numCorrectionsSources; x++) {
        initialSettings["correctionsPriority_" + correctionsSourceNames[x]] = correctionsSourcePriorities[x].toString();
    }

    // Note: recordsECEF and recordsGeodetic change very little so instead
    // of creating copy here, we will resend any entered coordinates every time.
}

// Add this setting to initialSettings - if it has not been added before
function addInitialSetting(id, val) {
    if ((id in initialSettings) == false) {
        initialSettings[id] = val;
        //console.log("Adding " + id + ":" + val + " to initialSettings");
    }
}

function hide(id) {
    ge(id).style.display = "none";
}

function show(id) {
    ge(id).style.display = "block";
}

// Replace the text of an info bubble (tooltip)
function setInfoText(id, text) {
    ge(id).setAttribute('data-bs-original-title', text);
}

function isElementShown(id) {
    if (ge(id).style.display == "block") {
        return (true);
    }
    return (false);
}

//Create CSV of all setting data that has changed from the original given to us
function sendData() {
    var settingCSV = "";
    var changedCount = 0;

    // Check input boxes and dropdowns
    var clsElements = document.querySelectorAll(".form-control, .form-dropdown");
    for (let x = 0; x < clsElements.length; x++) {
        var id = clsElements[x].id;
        // fixedHAEAPC is display only. adjustHAE() converts it into fixedAltitude, which is what the firmware uses.
        if (id == "fixedHAEAPC") continue;
        var currentValue = clsElements[x].value;
        if (initialSettings[id] !== currentValue) {
            settingCSV += id + "," + currentValue + ",";
            changedCount++;
            // updateInitialSettings will update initialSettings with the currentValue
        }
    }

    // Check boxes, radio buttons
    clsElements = document.querySelectorAll(".form-check-input:not(.fileManagerCheck), .form-radio");
    for (let x = 0; x < clsElements.length; x++) {
        var id = clsElements[x].id;
        // Base Assist is an action, not a stored base type: while it is selected, leave fixedBase unchanged
        if (ge("baseTypeAssist").checked && ((id == "baseTypeSurveyIn") || (id == "baseTypeFixed"))) continue;
        // Store boolean as string 'true'/'false' for consistent comparison with initialSettings
        var currentValue = clsElements[x].checked.toString();
        if (initialSettings[id] !== currentValue) {
            settingCSV += id + "," + currentValue + ",";
            changedCount++;
            // updateInitialSettings will update initialSettings with the currentValue
        }
    }

    // Records (ECEF and Geodetic) - For simplicity, we send the full list if any list element exists.
    for (let x = 0; x < recordsECEF.length; x++) {
        settingCSV += "stationECEF" + x + ',' + recordsECEF[x] + ",";
    }
    for (let x = 0; x < recordsGeodetic.length; x++) {
        settingCSV += "stationGeodetic" + x + ',' + recordsGeodetic[x] + ",";
    }

    // Corrections Priorities
    for (let x = 0; x < correctionsSourceNames.length; x++) {
        var id = "correctionsPriority_" + correctionsSourceNames[x];
        var currentValue = correctionsSourcePriorities[x].toString();
        if (initialSettings[id] !== currentValue) {
            settingCSV += id + ',' + currentValue + ",";
            changedCount++;
            // updateInitialSettings will update initialSettings with the currentValue
        }
    }

    console.log("Sending " + changedCount + " changed settings: " + settingCSV);

    var result = false;

    // Only send if there are changes (plus the always-sent records)
    if (settingCSV.length > 0) {
        websocket.send(settingCSV);
        sendDataTimeout = setTimeout(sendData, 2000);
        result = true;
    }

    return result;
}

//Once the changes have been sent, update initialSettings to avoid sending duplicates
function updateInitialSettings() {
    // Check input boxes and dropdowns
    var clsElements = document.querySelectorAll(".form-control, .form-dropdown");
    for (let x = 0; x < clsElements.length; x++) {
        var id = clsElements[x].id;
        var currentValue = clsElements[x].value;
        initialSettings[id] = currentValue;
    }

    // Check boxes, radio buttons
    clsElements = document.querySelectorAll(".form-check-input:not(.fileManagerCheck), .form-radio");
    for (let x = 0; x < clsElements.length; x++) {
        var id = clsElements[x].id;
        // Base Assist is an action, not a stored base type: while it is selected, leave fixedBase unchanged
        if (ge("baseTypeAssist").checked && ((id == "baseTypeSurveyIn") || (id == "baseTypeFixed"))) continue;
        // Store boolean as string 'true'/'false' for consistent comparison with initialSettings
        var currentValue = clsElements[x].checked.toString();
        initialSettings[id] = currentValue;
    }

    // Corrections Priorities
    for (let x = 0; x < correctionsSourceNames.length; x++) {
        var id = "correctionsPriority_" + correctionsSourceNames[x];
        var currentValue = correctionsSourcePriorities[x].toString();
        initialSettings[id] = currentValue;
    }
}

function showError(id, errorText) {
    ge(id + 'Error').innerHTML = '<br>Error: ' + errorText;
}
function clearError(id) {
    ge(id + 'Error').innerHTML = '';
}

function showSuccess(id, msg) {
    ge(id + 'Success').innerHTML = '<br>' + msg;
}
function clearSuccess(id) {
    ge(id + 'Success').innerHTML = '';
}

function showMsg(id, msg, error = false) {
    if (error == true) {
        try {
            ge(id).classList.remove('inlineSuccess');
            ge(id).classList.add('inlineError');
        }
        catch { }
    }
    else {
        try {
            ge(id).classList.remove('inlineError');
            ge(id).classList.add('inlineSuccess');
        }
        catch { }
    }
    ge(id).innerHTML = '<br>' + msg;
}
function showMsgError(id, msg) {
    showMsg(id, "Error: " + msg, true);
}
function clearMsg(id) {
    ge(id).innerHTML = '';
}

var errorCount = 0;
var erroredFields = []; // Field IDs that failed validation - reset and logged in validateFields()

function checkMessageValueUBX(id) {
    checkElementValue(id, 0, 255, "Must be between 0 and 255", "collapseGNSSConfigMsg");
}

function checkMessageValueUBXBase(id) {
    checkElementValue(id, 0, 255, "Must be between 0 and 255", "collapseGNSSConfigMsgBase");
}

function checkMessageValueUM980(id) {
    checkElementValue(id, 0, 65, "Must be between 0 and 65", "collapseGNSSConfigMsg");
}

function checkMessageValueUM980Base(id) {
    checkElementValue(id, 0, 65, "Must be between 0 and 65", "collapseGNSSConfigMsgBase");
}

function checkMessageValueLG290P01(id) {
    checkElementValue(id, 0, 1, "Must be between 0 and 1", "collapseGNSSConfigMsg");
}
function checkMessageValueLG290P0255(id) {
    checkElementValue(id, 0, 255, "Must be between 0 and 255", "collapseGNSSConfigMsg");
}

function checkMessageValueLG290P01200(id) {
    checkElementValue(id, 0, 1200, "Must be between 0 and 1200", "collapseGNSSConfigMsg");
}

function collapseSection(section, caret) {
    ge(section).classList.remove('show');
    ge(caret).classList.remove('icon-caret-down');
    ge(caret).classList.remove('icon-caret-up');
    ge(caret).classList.add('icon-caret-down');
}

function validateFields() {
    //Collapse all sections
    collapseSection("collapseProfileConfig", "profileCaret");
    collapseSection("collapseGNSSConfig", "gnssCaret");
    collapseSection("collapseGNSSConfigMsg", "gnssMsgCaret");
    collapseSection("collapseBaseConfig", "baseCaret");
    collapseSection("collapseGNSSConfigMsgBase", "baseMsgCaret");
    collapseSection("collapsePortsConfig", "portsCaret");
    collapseSection("collapseWiFiConfig", "wifiCaret");
    collapseSection("collapseTCPUDPConfig", "tcpUdpCaret");
    collapseSection("collapseRadioConfig", "radioCaret");
    collapseSection("collapseCorrectionsPriorityConfig", "correctionsCaret");
    collapseSection("collapseInstrumentConfig", "instrumentCaret");
    collapseSection("collapseSystemConfig", "systemCaret");
    collapseSection("collapseEthernetConfig", "ethernetCaret");
    collapseSection("collapseNTPConfig", "ntpCaret");
    collapseSection("collapseFileManager", "fileManagerCaret");

    errorCount = 0;
    erroredFields = [];

    //Profile Config
    checkElementString("profileNameSelected", 1, 49, "Must be 1 to 49 characters", "collapseProfileConfig");

    //GNSS Config
    checkElementValue("measurementRateHz", 0.00012, 10, "Must be between 0.00012 and 10Hz", "collapseGNSSConfig");
    if (tiltOnline && ge("enableTiltCompensation").checked && (ge("measurementRateHz").value < 5)) {
        ge("measurementRateHzError").innerHTML = 'Error: Tilt compensation needs a measurement rate of 5Hz or faster. Disable tilt compensation to use a slower rate.';
        ge("collapseGNSSConfig").classList.add('show');
        errorCount++;
        erroredFields.push("measurementRateHz");
    }
    checkConstellations();

    checkElementValue("minElev", 0, 90, "Must be between 0 and 90", "collapseGNSSConfig");
    checkElementValue("minCN0", 0, 90, "Must be between 0 and 90", "collapseGNSSConfig");
    if (isElementShown("lg290pGnssSettings") == true) {
        checkElementValue("rtcmMinElev", -90, 90, "Must be between -90 and 90", "collapseGNSSConfig");
    }
    if ((isElementShown("geoidSettings") == true) && (ge("enableCustomGeoidSeparation").checked == true)) {
        checkElementValue("customGeoidSeparation", -200, 200, "Must be between -200 and 200", "collapseGNSSConfig");
    }
    if (isElementShown("lg290pRtkDifferentialAgeConfig") == true) {
        checkElementValue("lg290pRtkDifferentialAge", 1, 600, "Must be between 1 and 600", "collapseGNSSConfig");
    }

    if (isElementShown("pppSettings") == true) {
        if (ge("pppMode").value > 0) {
            // Only check PPP service settings on platforms that have PPP service settings
            // ie - Torch *has* PPP service, but no PPP service settings, so do not check them
            if ((platformPrefix == "TX2") || (platformPrefix == "Postcard") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
                checkElementValue("pppTimeout", 90, 180, "Must be 90 to 180", "collapseGNSSConfig");
                checkElementValue("pppHorizontalConvergence", 0.0, 5.0, "Must be 0.0 to 5.0", "collapseGNSSConfig");
                checkElementValue("pppVerticalConvergence", 0.0, 5.0, "Must be 0.0 to 5.0", "collapseGNSSConfig");
            }
        }
    }

    if (ge("enableNtripClient").checked == true) {
        checkElementString("ntripClientCasterHost", 1, 45, "Must be 1 to 45 characters", "collapseGNSSConfig");
        checkElementValue("ntripClientCasterPort", 1, 99999, "Must be 1 to 99999", "collapseGNSSConfig");
        checkElementString("ntripClientMountPoint", 1, 30, "Must be 1 to 30 characters", "collapseGNSSConfig");
        checkElementCasterUser("ntripClientCasterHost", "ntripClientCasterUser", "rtk2go.com", "User must use their email address", "collapseGNSSConfig");
    }

    if (isElementShown("rtcm1033Settings") == true) {
        checkElementString("rtcm1033AntennaDescriptor", 0, 20, "Must be 0 to 20 characters", "collapseGNSSConfig");
        checkElementString("rtcm1033AntennaSerialNr", 0, 20, "Must be 0 to 20 characters", "collapseGNSSConfig");
        checkElementValue("rtcm1033AntennaSetupID", 0, 255, "Must be 0 to 255", "collapseGNSSConfig");
    }

    //Check all UBX message boxes
    //match all ids starting with ubxMessageRate_
    if (platformPrefix == "EVK") {
        let ubxMessages = document.querySelectorAll('input[id^=ubxMessageRate_]');
        for (let x = 0; x < ubxMessages.length; x++) {
            let messageName = ubxMessages[x].id;
            checkMessageValueUBX(messageName);
        }
        ubxMessages = document.querySelectorAll('input[id^=ubxMessageRateBase_]');
        for (let x = 0; x < ubxMessages.length; x++) {
            let messageName = ubxMessages[x].id;
            checkMessageValueUBXBase(messageName);
        }
    }

    //Check all UM980 message boxes
    else if (platformPrefix == "Torch") {
        let messages = document.querySelectorAll('input[id^=messageRateNMEA_]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkMessageValueUM980(messageName);
        }
        messages = document.querySelectorAll('input[id^=messageRateRTCMRover_]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkMessageValueUM980(messageName);
        }
        messages = document.querySelectorAll('input[id^=messageRateRTCMBase_]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkMessageValueUM980Base(messageName);
        }
    }

    //Check Mosaic-X5 RTCM intervals
    else if ((platformPrefix == "Facet X5") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "Mosaic-X5"))) {
        let messages = document.querySelectorAll('input[id^=messageIntervalRTCMRover]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkElementValue(messageName, 0.1, 600.0, "Must be between 0.1 and 600.0", "collapseGNSSConfigMsg");
        }
        messages = document.querySelectorAll('input[id^=messageIntervalRTCMBase]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkElementValue(messageName, 0.1, 600.0, "Must be between 0.1 and 600.0", "collapseGNSSConfigMsgBase");
        }
    }

    //Check all LG290P message boxes
    else if ((platformPrefix == "Postcard") || (platformPrefix == "TX2") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
        let messages = document.querySelectorAll('input[id^=messageRateNMEA_]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkMessageValueLG290P01(messageName);
        }

        // TODO - Some RTCM messages are 0 to 1, some are 0 to 1200.
        messages = document.querySelectorAll('input[id^=messageRateRTCMRover_]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkMessageValueLG290P01200(messageName);
        }
        messages = document.querySelectorAll('input[id^=messageRateRTCMBase_]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkMessageValueLG290P01200(messageName);
        }

        messages = document.querySelectorAll('input[id^=messageRatePQTM_]');
        for (let x = 0; x < messages.length; x++) {
            let messageName = messages[x].id;
            checkMessageValueLG290P0255(messageName);
        }
    }

    //System message rates - only the rows this platform shows
    let systemMessages = document.querySelectorAll('input[id^=systemMessageRate_]');
    for (let x = 0; x < systemMessages.length; x++) {
        let messageName = systemMessages[x].id;
        if (isElementShown("systemMessageRow_" + messageName.split('_')[1])) {
            checkElementValue(messageName, 0, 3600, "Must be between 0 and 3600", "collapseSystemMessages");
            if (erroredFields.includes(messageName))
                ge("collapseGNSSConfig").classList.add('show');
        }
    }

    //Base Config
    if (ge("baseTypeSurveyIn").checked == true) {
        checkElementValue("observationSeconds", 60, 600, "Must be between 60 to 600", "collapseBaseConfig");
        checkElementValue("observationPositionAccuracy", 1, 10, "Must be between 1.0 to 10.0", "collapseBaseConfig");
    }
    else if (ge("baseTypeFixed").checked == true) {
        if (ge("fixedBaseCoordinateTypeECEF").checked == true) {
            checkElementValue("fixedEcefX", -7000000, 7000000, "Must be -7000000 to 7000000", "collapseBaseConfig");
            checkElementValue("fixedEcefY", -7000000, 7000000, "Must be -7000000 to 7000000", "collapseBaseConfig");
            checkElementValue("fixedEcefZ", -7000000, 7000000, "Must be -7000000 to 7000000", "collapseBaseConfig");
        }
        else {
            checkLatLong(); //Verify Lat/Long input type
            checkElementValue("fixedAltitude", -11034, 8849, "Must be -11034 to 8849", "collapseBaseConfig");

            checkElementValue("antennaHeightM", -15, 15, "Must be -15 to 15", "collapseInstrumentConfig");
            checkElementValue("antennaPhaseCenter", -200.0, 200.0, "Must be -200.0 to 200.0", "collapseInstrumentConfig");
        }
    }

    if (ge("enableNtripServer").checked == true) {
        checkElementString("ntripServerCasterHost_0", 1, 49, "Must be 1 to 49 characters", "ntripServerConfig0");
        checkElementValue("ntripServerCasterPort_0", 1, 99999, "Must be 1 to 99999", "ntripServerConfig0");
        checkElementString("ntripServerCasterUser_0", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig0");
        checkElementString("ntripServerCasterUserPW_0", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig0");
        checkElementString("ntripServerMountPoint_0", 1, 49, "Must be 1 to 49 characters", "ntripServerConfig0");
        checkElementString("ntripServerMountPointPW_0", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig0");
        checkElementString("ntripServerCasterHost_1", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig1");
        checkElementValue("ntripServerCasterPort_1", 0, 99999, "Must be 0 to 99999", "ntripServerConfig1");
        checkElementString("ntripServerCasterUser_1", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig1");
        checkElementString("ntripServerCasterUserPW_1", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig1");
        checkElementString("ntripServerMountPoint_1", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig1");
        checkElementString("ntripServerMountPointPW_1", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig1");
        checkElementString("ntripServerCasterHost_2", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig2");
        checkElementValue("ntripServerCasterPort_2", 0, 99999, "Must be 0 to 99999", "ntripServerConfig2");
        checkElementString("ntripServerCasterUser_2", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig2");
        checkElementString("ntripServerCasterUserPW_2", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig2");
        checkElementString("ntripServerMountPoint_2", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig2");
        checkElementString("ntripServerMountPointPW_2", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig2");
        checkElementString("ntripServerCasterHost_3", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig3");
        checkElementValue("ntripServerCasterPort_3", 0, 99999, "Must be 0 to 99999", "ntripServerConfig3");
        checkElementString("ntripServerCasterUser_3", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig3");
        checkElementString("ntripServerCasterUserPW_3", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig3");
        checkElementString("ntripServerMountPoint_3", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig3");
        checkElementString("ntripServerMountPointPW_3", 0, 49, "Must be 0 to 49 characters", "ntripServerConfig3");
    }

    //Port Config
    if (ge("enableExternalPulse").checked == true) {
        checkElementValue("externalPulseTimeBetweenPulse", 1, 60000000, "Must be 1 to 60,000,000", "collapsePortsConfig");
        checkElementValue("externalPulseLength", 1, 60000000, "Must be 1 to 60,000,000", "collapsePortsConfig");
    }

    //WiFi Config
    checkElementString("wifiNetwork_0SSID", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementString("wifiNetwork_0Password", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementString("wifiNetwork_1SSID", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementString("wifiNetwork_1Password", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementString("wifiNetwork_2SSID", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementString("wifiNetwork_2Password", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementString("wifiNetwork_3SSID", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementString("wifiNetwork_3Password", 0, 49, "Must be 0 to 49 characters", "collapseWiFiConfig");
    checkElementValue("wifiChannel", 1, 14, "Must be 1 to 14", "collapseWiFiConfig");

    //TCP/UDP Config
    if (ge("enableTcpClient").checked == true) {
        checkElementValue("tcpClientPort", 1, 65535, "Must be 1 to 65535", "collapseTCPUDPConfig");
        checkElementString("tcpClientHost", 1, 49, "Must be 1 to 49 characters", "collapseTCPUDPConfig");
    }
    if (ge("enableTcpServer").checked == true) {
        checkElementValue("tcpServerPort", 1, 65535, "Must be 1 to 65535", "collapseTCPUDPConfig");
    }
    if (ge("enableUdpServer").checked == true) {
        checkElementValue("udpServerPort", 1, 65535, "Must be 1 to 65535", "collapseTCPUDPConfig");
    }
    //On Ethernet, TCP Client and Server can not be enabled at the same time
    //But, on WiFi, they can be...
    //checkCheckboxMutex("enableTcpClient", "enableTcpServer", "TCP Client and Server can not be enabled at the same time", "collapseTCPUDPConfig");

    //Radio Config
    if (ge("enableLora").checked == true) {
        checkElementValue("loraCoordinationFrequency", 903, 927, "Must be 903 to 927", "collapseRadioConfig");

        checkElementValue("loraTransmitGain", 0, 13, "Must be 0 to 13", "collapseRadioConfig");

        if (platformPrefix == "Torch")
            checkElementValue("loraSerialInteractionTimeout", 10, 600, "Must be 10 to 600", "collapseRadioConfig");
    }

    //Corrections Config
    checkElementValue("correctionsSourcesLifetime", 5, 120, "Must be 5 to 120", "collapseCorrectionsPriorityConfig");

    //Instrument Config
    checkElementValue("antennaHeightM", -15, 15, "Must be -15 to 15", "collapseInstrumentConfig");
    checkElementValue("antennaPhaseCenter", -200.0, 200.0, "Must be -200.0 to 200.0", "collapseInstrumentConfig");
    if (isElementShown("tiltConfig")) {
        if (ge("enableBaseMotionGuard").checked == true)
            checkElementValue("baseMotionThreshold", 0.5, 10, "Must be 0.5 to 10", "collapseInstrumentConfig");
        if (ge("enableTiltCompensation").checked == true)
            checkElementValue("tiltBridgeSeconds", 0, 10, "Must be 0 to 10", "collapseInstrumentConfig");
    }

    //System Config
    if (ge("enableLogging").checked == true) {
        checkElementValue("maxLogTime", 0, 1051200, "Must be 0 to 1,051,200", "collapseSystemConfig");
        checkElementValue("maxLogLength", 0, 2880, "Must be 0 to 2880", "collapseSystemConfig");
    }

    if (ge("enableARPLogging").checked == true) {
        checkElementValue("ARPLoggingInterval", 1, 600, "Must be 1 to 600", "collapseSystemConfig");
    }

    if (ge("enableAutoFirmwareUpdate").checked == true) {
        checkElementValue("autoFirmwareCheckMinutes", 1, 999999, "Must be 1 to 999999", "collapseSystemConfig");
    }

    if (ge("enableAutoReset").checked == true) {
        checkElementValue("rebootMinutes", 0, 4294967, "Must be 0 to 4,294,967", "collapseSystemConfig");
    }

    if (ge("shutdownNoChargeTimeoutMinutesCheckbox").checked == true) {
        checkElementValue("shutdownNoChargeTimeoutMinutes", 0, 10080, "Must be 0 to 10,080", "collapseSystemConfig");
    }

    //Ethernet
    if (platformPrefix == "EVK") {
        checkElementIPAddress("ethernetIP", "Must be nnn.nnn.nnn.nnn", "collapseEthernetConfig");
        checkElementIPAddress("ethernetDNS", "Must be nnn.nnn.nnn.nnn", "collapseEthernetConfig");
        checkElementIPAddress("ethernetGateway", "Must be nnn.nnn.nnn.nnn", "collapseEthernetConfig");
        checkElementIPAddress("ethernetSubnet", "Must be nnn.nnn.nnn.nnn", "collapseEthernetConfig");
        checkElementValue("ethernetNtpPort", 0, 65535, "Must be 0 to 65535", "collapseEthernetConfig");
    }

    //NTP
    if (platformPrefix == "EVK") {
        checkElementValue("ntpPollExponent", 3, 17, "Must be 3 to 17", "collapseNTPConfig");
        checkElementValue("ntpPrecision", -30, 0, "Must be -30 to 0", "collapseNTPConfig");
        checkElementValue("ntpRootDelay", 0, 10000000, "Must be 0 to 10,000,000", "collapseNTPConfig");
        checkElementValue("ntpRootDispersion", 0, 10000000, "Must be 0 to 10,000,000", "collapseNTPConfig");
        checkElementString("ntpReferenceId", 1, 4, "Must be 1 to 4 chars", "collapseNTPConfig");
    }

    if (errorCount > 0) {
        console.log("validateFields: " + errorCount + " error(s) found in field(s): " + erroredFields.join(", "));
    }
}

var currentProfileNumber = 0;

function changeProfile() {
    validateFields();

    if (errorCount == 1) {
        showError('saveBtn', "Please clear " + errorCount + " error");
        clearSuccess('saveBtn');
        $("input[name=profileRadio][value=" + currentProfileNumber + "]").prop('checked', true);
    }
    else if (errorCount > 1) {
        showError('saveBtn', "Please clear " + errorCount + " errors");
        clearSuccess('saveBtn');
        $("input[name=profileRadio][value=" + currentProfileNumber + "]").prop('checked', true);
    }
    else {
        ge("profileChangeMessage").innerHTML = 'Loading. Please wait...';

        // Force both message menus to rebuild after profile switch.
        // Otherwise the expanded lists can show stale rates from the previous profile.
        invalidateMessageRateMenus();

        currentProfileNumber = document.querySelector('input[name=profileRadio]:checked').value;

        clearError('saveBtn');
        var dataSent = sendData();
        if (dataSent == true) {
            showSuccess('saveBtn', "Saving...");
        }
        else {
            // If nothing changed, immediately report success.
            showSuccess('saveBtn', "No changes detected.");
        }

        websocket.send("setProfile," + currentProfileNumber + ",");

        ge("collapseProfileConfig").classList.add('show');
        collapseSection("collapseGNSSConfig", "gnssCaret");
        collapseSection("collapseGNSSConfigMsg", "gnssMsgCaret");
        collapseSection("collapseBaseConfig", "baseCaret");
        collapseSection("collapseGNSSConfigMsgBase", "baseMsgCaret");
        collapseSection("collapsePortsConfig", "portsCaret");
        collapseSection("collapseWiFiConfig", "wifiCaret");
        collapseSection("collapseTCPUDPConfig", "tcpUdpCaret");
        collapseSection("collapseRadioConfig", "radioCaret");
        collapseSection("collapseCorrectionsPriorityConfig", "correctionsCaret");
        collapseSection("collapseInstrumentConfig", "instrumentCaret");
        collapseSection("collapseSystemConfig", "systemCaret");

        collapseSection("collapseEthernetConfig", "ethernetCaret");
        collapseSection("collapseNTPConfig", "ntpCaret");
        collapseSection("collapseFileManager", "fileManagerCaret");
    }
}

function saveConfig() {
    clearSuccess('nmeaDefaults');
    clearSuccess('loggingDefaults');

    validateFields();

    if (errorCount == 1) {
        showError('saveBtn', "Please clear " + errorCount + " error");
        clearSuccess('saveBtn');
    }
    else if (errorCount > 1) {
        showError('saveBtn', "Please clear " + errorCount + " errors");
        clearSuccess('saveBtn');
    }
    else {
        clearError('saveBtn');
        var dataSent = sendData();
        if (dataSent == true) {
            showSuccess('saveBtn', "Saving...");
        }
        else {
            // If nothing changed, immediately report success.
            showSuccess('saveBtn', "No changes detected.");
        }
    }

}

function checkConstellations() {
    if ((ge("constellation_GPS").checked == false)
        && (ge("constellation_Galileo").checked == false)
        && (ge("constellation_BeiDou").checked == false)
        && (ge("constellation_GLONASS").checked == false)) {
        ge("collapseGNSSConfig").classList.add('show');
        showError('gnssConstellations', "Please choose one constellation");
        errorCount++;
        erroredFields.push("gnssConstellations");
    }
    else
        clearError("gnssConstellations");
}

function checkBitMapValue(id, min, max, bitMap, errorText, collapseID) {
    var value = ge(id).value;
    var mask = ge(bitMap).value;
    if ((value < min) || (value > max) || ((mask & (1 << value)) == 0)) {
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else {
        clearError(id);
    }
}

//Check if Lat/Long input types are decipherable
function checkLatLong() {
    var id = "fixedLatText";
    var collapseID = "collapseBaseConfig";
    ge("detectedFormatText").value = "";

    var inputTypeLat = identifyInputType(ge(id).value)
    if (inputTypeLat == CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) {
        var errorText = "Coordinate format unknown";
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else if ((convertedCoordinate < -90) || (convertedCoordinate > 90)) {
        var errorText = "Must be -90 to 90";
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else
        clearError(id);

    id = "fixedLongText";
    var inputTypeLong = identifyInputType(ge(id).value)
    if (inputTypeLong == CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) {
        var errorText = "Coordinate format unknown";
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else if ((convertedCoordinate < -180) || (convertedCoordinate > 180)) {
        var errorText = "Must be -180 to 180";
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else
        clearError(id);

    if (inputTypeLong != inputTypeLat) {
        var errorText = "Formats must match";
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
        ge("detectedFormatText").innerHTML = printableInputType(CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN);
    }
    else
        ge("detectedFormatText").innerHTML = printableInputType(inputTypeLat);
}

//Based on the coordinateInputType, format the lat/long text boxes
function updateLatLong() {
    ge("fixedLatText").value = convertInput(fixedLat, coordinateInputType);
    ge("fixedLongText").value = convertInput(fixedLong, coordinateInputType);
    checkLatLong(); //Updates the detected format
}

function checkElementValue(id, min, max, errorText, collapseID) {
    var value = ge(id).value;
    if ((value < min) || (value > max) || (value == "")) {
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        if (collapseID == "collapseGNSSConfigMsg") {
            ge("collapseGNSSConfig").classList.add('show');
        }
        if (collapseID == "collapseGNSSConfigMsgBase") {
            ge("collapseBaseConfig").classList.add('show');
        }
        errorCount++;
        erroredFields.push(id);
    }
    else
        clearError(id);
}

function checkElementString(id, min, max, errorText, collapseID) {
    var value = ge(id).value;
    if ((value.length < min) || (value.length > max)) {
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        if (collapseID == "ntripServerConfig0") {
            ge("collapseBaseConfig").classList.add('show');
            ge("ntripServerConfig").classList.add('show');
            ge("ntripServerConfig0").classList.add('show');
        }
        else if (collapseID == "ntripServerConfig1") {
            ge("collapseBaseConfig").classList.add('show');
            ge("ntripServerConfig").classList.add('show');
            ge("ntripServerConfig1").classList.add('show');
        }
        else if (collapseID == "ntripServerConfig2") {
            ge("collapseBaseConfig").classList.add('show');
            ge("ntripServerConfig").classList.add('show');
            ge("ntripServerConfig2").classList.add('show');
        }
        else if (collapseID == "ntripServerConfig3") {
            ge("collapseBaseConfig").classList.add('show');
            ge("ntripServerConfig").classList.add('show');
            ge("ntripServerConfig3").classList.add('show');
        }
        else
            ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else
        clearError(id);
}

function checkElementStringSpacesNoCommas(id, min, max, errorText, collapseID) {
    var value = ge(id).value;
    var commas = value.split(',');
    var spaces = value.split(' ');
    if ((value.length < min) || (value.length > max) || (commas.length > 1) || (spaces.length == 1)) {
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else
        clearError(id);
}

function checkElementIPAddress(id, errorText, collapseID) {
    var value = ge(id).value;
    var data = value.split('.');
    if ((data.length != 4)
        || ((data[0] == "") || (isNaN(Number(data[0]))) || (data[0] < 0) || (data[0] > 255))
        || ((data[1] == "") || (isNaN(Number(data[1]))) || (data[1] < 0) || (data[1] > 255))
        || ((data[2] == "") || (isNaN(Number(data[2]))) || (data[2] < 0) || (data[2] > 255))
        || ((data[3] == "") || (isNaN(Number(data[3]))) || (data[3] < 0) || (data[3] > 255))) {
        ge(id + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id);
    }
    else
        clearError(id);
}

function checkElementCasterUser(host, user, url, errorText, collapseID) {
    if (ge(host).value.toLowerCase().includes(url)) {
        var value = ge(user).value;
        if ((value.length < 1) || (value.length > 49)) {
            ge(user + 'Error').innerHTML = 'Error: ' + errorText;
            ge(collapseID).classList.add('show');
            errorCount++;
            erroredFields.push(user);
        }
        else
            clearError(user);
    }
    else
        clearError(user);
}

function checkCheckboxMutex(id1, id2, errorText, collapseID) {
    if ((ge(id1).checked == true) && (ge(id2).checked == true)) {
        ge(id1 + 'Error').innerHTML = 'Error: ' + errorText;
        ge(id2 + 'Error').innerHTML = 'Error: ' + errorText;
        ge(collapseID).classList.add('show');
        errorCount++;
        erroredFields.push(id1, id2);
    }
    else {
        clearError(id1);
        clearError(id2);
    }
}

function clearElement(id, value) {
    ge(id).value = value;
    clearError(id);
}

function resetToFactoryDefaults() {
    websocket.send("factoryDefaultReset,1,");

    hide("mainPage");
    show("factoryResetInProcess");
}

function resetToCorrectionsPriorityDefaults() {
    for (let x = 0; x < correctionsSourcePriorities.length; x++) {
        correctionsSourcePriorities[x] = x;
    }

    updateCorrectionsPriorities();
}

function zeroMessages() {
    //match all input ids starting with ubxMessageRate_ (not ubxMessageRateBase_)
    var ubxMessages = document.querySelectorAll('input[id^=ubxMessageRate_]');
    for (let x = 0; x < ubxMessages.length; x++) {
        var messageName = ubxMessages[x].id;
        ge(messageName).value = 0;
    }
    //match messageRateNMEA_
    var messages = document.querySelectorAll('input[id^=messageRateNMEA_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).value = 0.00;
    }
    //match messageRateRTCMRover_
    messages = document.querySelectorAll('input[id^=messageRateRTCMRover_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).value = 0.00;
    }
    //match all select ids starting with messageStreamNMEA_
    messages = document.querySelectorAll('select[id^=messageStreamNMEA_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).value = 0;
    }
    //match messageIntervalRTCMRover_
    messages = document.querySelectorAll('input[id^=messageIntervalRTCMRover_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).value = 1.0;
    }
    //match messageEnabledRTCMRover_
    messages = document.querySelectorAll('input[id^=messageEnabledRTCMRover_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).checked = false;
    }
    //match messageRatePQTM_
    messages = document.querySelectorAll('input[id^=messageRatePQTM_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).checked = false;
    }
}

function zeroBaseMessages() {
    //match all ids starting with ubxMessageRateBase_ (not ubxMessageRate_)
    var ubxMessages = document.querySelectorAll('input[id^=ubxMessageRateBase_]');
    for (let x = 0; x < ubxMessages.length; x++) {
        var messageName = ubxMessages[x].id;
        ge(messageName).value = 0;
    }
    //match messageRateRTCMBase_
    var messages = document.querySelectorAll('input[id^=messageRateRTCMBase_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).value = 0.00;
    }
    //match messageIntervalRTCMBase_
    messages = document.querySelectorAll('input[id^=messageIntervalRTCMBase_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).value = 1.0;
    }
    //match messageEnabledRTCMBase_
    messages = document.querySelectorAll('input[id^=messageEnabledRTCMBase_]');
    for (let x = 0; x < messages.length; x++) {
        var messageName = messages[x].id;
        ge(messageName).checked = false;
    }
}

function resetToSurveyingDefaults() {
    clearSuccess('loggingDefaults');

    zeroMessages();
    if ((platformPrefix == "EVK") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS.substring(0, 3) == "ZED"))) {
        ge("ubxMessageRate_NMEA_GGA").value = 1;
        ge("ubxMessageRate_NMEA_GSA").value = 1;
        ge("ubxMessageRate_NMEA_GST").value = 1;
        ge("ubxMessageRate_NMEA_GSV").value = 4;
        ge("ubxMessageRate_NMEA_RMC").value = 1;
    }
    else if (platformPrefix == "Torch") {
        ge("messageRateNMEA_GPGGA").value = 0.5;
        ge("messageRateNMEA_GPGSA").value = 0.5;
        ge("messageRateNMEA_GPGST").value = 0.5;
        ge("messageRateNMEA_GPGSV").value = 1.0;
        ge("messageRateNMEA_GPRMC").value = 0.5;
    }
    else if ((platformPrefix == "Facet X5") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "Mosaic-X5"))) {
        ge("streamIntervalNMEA_0").value = 6; //msec500
        ge("streamIntervalNMEA_1").value = 7; //sec1
        ge("messageStreamNMEA_GGA").value = 1;
        ge("messageStreamNMEA_GSA").value = 1;
        ge("messageStreamNMEA_GST").value = 1;
        ge("messageStreamNMEA_GSV").value = 2;
        ge("messageStreamNMEA_RMC").value = 1;

        ge("messageIntervalRTCMRover_RTCM1033").value = 10.0;
    }
    else if ((platformPrefix == "Postcard") || (platformPrefix == "TX2") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
        ge("messageRateNMEA_RMC").value = 1;
        ge("messageRateNMEA_GGA").value = 1;
        ge("messageRateNMEA_GSV").value = 1;
        ge("messageRateNMEA_GSA").value = 1;
        ge("messageRateNMEA_VTG").value = 1;
        ge("messageRateNMEA_GLL").value = 1;
        ge("messageRateNMEA_GST").value = 1; //Supported on >= v4
    }

    showSuccess('nmeaDefaults', "Default messages applied");
}
function resetToLoggingDefaults() {
    clearSuccess('nmeaDefaults');

    zeroMessages();
    if ((platformPrefix == "EVK") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS.substring(0, 3) == "ZED"))) {
        ge("ubxMessageRate_NMEA_GGA").value = 1;
        ge("ubxMessageRate_NMEA_GSA").value = 1;
        ge("ubxMessageRate_NMEA_GST").value = 1;
        ge("ubxMessageRate_NMEA_GSV").value = 4;
        ge("ubxMessageRate_NMEA_RMC").value = 1;

        ge("ubxMessageRate_RXM_RAWX").value = 1;
        ge("ubxMessageRate_RXM_SFRBX").value = 1;
    }
    else if (platformPrefix == "Torch") {
        ge("messageRateNMEA_GPGGA").value = 1;
        ge("messageRateNMEA_GPGSA").value = 1;
        ge("messageRateNMEA_GPGST").value = 1;
        ge("messageRateNMEA_GPGSV").value = 5; // Limit to 1 per 5 seconds
        ge("messageRateNMEA_GPRMC").value = 1;

        ge("messageRateRTCMRover_RTCM1019").value = 30;
        ge("messageRateRTCMRover_RTCM1020").value = 30;
        ge("messageRateRTCMRover_RTCM1042").value = 30;
        ge("messageRateRTCMRover_RTCM1046").value = 30;

        ge("messageRateRTCMRover_RTCM1074").value = 30;
        ge("messageRateRTCMRover_RTCM1084").value = 30;
        ge("messageRateRTCMRover_RTCM1094").value = 30;
        ge("messageRateRTCMRover_RTCM1124").value = 30;
    }
    else if ((platformPrefix == "Postcard") || (platformPrefix == "TX2") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
        ge("messageRateNMEA_RMC").value = 1;
        ge("messageRateNMEA_GGA").value = 1;
        ge("messageRateNMEA_GSV").value = 1;
        ge("messageRateNMEA_GSA").value = 1;
        ge("messageRateNMEA_VTG").value = 1;
        ge("messageRateNMEA_GLL").value = 1;
        ge("messageRateNMEA_GST").value = 1; // Supported on >= v4

        // Match option 11 of the serial menu: ephemeris and GPS/GLONASS/Galileo MSM every 30 seconds
        ge("messageRateRTCMRover_RTCM3-1019").value = 30;
        ge("messageRateRTCMRover_RTCM3-107X").value = 30;
        ge("messageRateRTCMRover_RTCM3-108X").value = 30;
        ge("messageRateRTCMRover_RTCM3-109X").value = 30;

        // PPP logging overrides: 15 degree elevation mask, 30 dBHz C/N0 mask, 1Hz fix rate
        ge("minElev").value = 15;
        ge("minCN0").value = 30;
        ge("measurementRateHz").value = 1;
        ge("measurementRateHz").dispatchEvent(new CustomEvent('change'));
    }
    else if ((platformPrefix == "Facet X5") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "Mosaic-X5"))) {
        ge("streamIntervalNMEA_0").value = 6; //msec500
        ge("streamIntervalNMEA_1").value = 7; //sec1
        ge("messageStreamNMEA_GGA").value = 1;
        ge("messageStreamNMEA_GSA").value = 1;
        ge("messageStreamNMEA_GST").value = 1;
        ge("messageStreamNMEA_GSV").value = 2;
        ge("messageStreamNMEA_RMC").value = 1;

        ge("messageIntervalRTCMRover_RTCM1033").value = 10.0;

        ge("messageEnabledRTCMRover_RTCM1019").checked = true;
        ge("messageEnabledRTCMRover_RTCM1020").checked = true;
        ge("messageEnabledRTCMRover_RTCM1042").checked = true;
        ge("messageEnabledRTCMRover_RTCM1046").checked = true;
        ge("messageEnabledRTCMRover_MSM4").checked = true;

        // Match option 12 of the serial menu: MSM4 at 1Hz, RTCM1019/1020/1042/1046 every 5s
        ge("messageIntervalRTCMRover_RTCM1019").value = 5.0;
        ge("messageIntervalRTCMRover_RTCM1020").value = 5.0;
        ge("messageIntervalRTCMRover_RTCM1042").value = 5.0;
        ge("messageIntervalRTCMRover_RTCM1046").value = 5.0;
        ge("messageIntervalRTCMRover_MSM4").value = 1.0;
    }

    showSuccess('loggingDefaults', "PPP logging applied");
}

function resetToRTCMDefaults() {
    zeroBaseMessages();
    if ((platformPrefix == "EVK") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS.substring(0, 3) == "ZED"))) {
        ge("ubxMessageRateBase_RTCM_1005").value = 1;
        ge("ubxMessageRateBase_RTCM_1074").value = 1;
        ge("ubxMessageRateBase_RTCM_1077").value = 0;
        ge("ubxMessageRateBase_RTCM_1084").value = 1;
        ge("ubxMessageRateBase_RTCM_1087").value = 0;

        ge("ubxMessageRateBase_RTCM_1094").value = 1;
        ge("ubxMessageRateBase_RTCM_1097").value = 0;
        ge("ubxMessageRateBase_RTCM_1124").value = 1;
        ge("ubxMessageRateBase_RTCM_1127").value = 0;
        ge("ubxMessageRateBase_RTCM_1230").value = 10;

        ge("ubxMessageRateBase_RTCM_4072_0").value = 0;
        ge("ubxMessageRateBase_RTCM_4072_1").value = 0;
    }
    else if (platformPrefix == "Torch") {
        ge("messageRateRTCMBase_RTCM1005").value = 1.0;
        ge("messageRateRTCMBase_RTCM1033").value = 10.0;
        ge("messageRateRTCMBase_RTCM1074").value = 1.0;
        ge("messageRateRTCMBase_RTCM1084").value = 1.0;
        ge("messageRateRTCMBase_RTCM1094").value = 1.0;
        ge("messageRateRTCMBase_RTCM1124").value = 1.0;
    }
    else if ((platformPrefix == "Postcard") || (platformPrefix == "TX2") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
        ge("messageRateRTCMBase_RTCM3-1005").value = 1;

        ge("messageRateRTCMBase_RTCM3-107X").value = 1;
        ge("messageRateRTCMBase_RTCM3-108X").value = 1;
        ge("messageRateRTCMBase_RTCM3-109X").value = 1;
        ge("messageRateRTCMBase_RTCM3-111X").value = 1;
        ge("messageRateRTCMBase_RTCM3-112X").value = 1;
        ge("messageRateRTCMBase_RTCM3-113X").value = 1;
    }
    else if ((platformPrefix == "Facet X5") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "Mosaic-X5"))) {
        ge("messageIntervalRTCMBase_RTCM1033").value = 10.0;

        ge("messageEnabledRTCMBase_RTCM1005").checked = true;
        ge("messageEnabledRTCMBase_RTCM1033").checked = true;
        ge("messageEnabledRTCMBase_MSM4").checked = true;
    }
}

function resetToRTCMLowBandwidth() {
    zeroBaseMessages();
    if ((platformPrefix == "EVK") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS.substring(0, 3) == "ZED"))) {
        ge("ubxMessageRateBase_RTCM_1005").value = 10;
        ge("ubxMessageRateBase_RTCM_1074").value = 2;
        ge("ubxMessageRateBase_RTCM_1077").value = 0;
        ge("ubxMessageRateBase_RTCM_1084").value = 2;
        ge("ubxMessageRateBase_RTCM_1087").value = 0;

        ge("ubxMessageRateBase_RTCM_1094").value = 2;
        ge("ubxMessageRateBase_RTCM_1097").value = 0;
        ge("ubxMessageRateBase_RTCM_1124").value = 2;
        ge("ubxMessageRateBase_RTCM_1127").value = 0;
        ge("ubxMessageRateBase_RTCM_1230").value = 10;

        ge("ubxMessageRateBase_RTCM_4072_0").value = 0;
        ge("ubxMessageRateBase_RTCM_4072_1").value = 0;
    }
    else if (platformPrefix == "Torch") {
        ge("messageRateRTCMBase_RTCM1005").value = 2.0;
        ge("messageRateRTCMBase_RTCM1033").value = 10.0;
        ge("messageRateRTCMBase_RTCM1074").value = 2.0;
        ge("messageRateRTCMBase_RTCM1084").value = 2.0;
        ge("messageRateRTCMBase_RTCM1094").value = 2.0;
        ge("messageRateRTCMBase_RTCM1124").value = 2.0;
    }
    else if ((platformPrefix == "Postcard") || (platformPrefix == "TX2") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
        ge("messageRateRTCMBase_RTCM3-1005").value = 10;

        ge("messageRateRTCMBase_RTCM3-107X").value = 2;
        ge("messageRateRTCMBase_RTCM3-108X").value = 2;
        ge("messageRateRTCMBase_RTCM3-109X").value = 2;
        ge("messageRateRTCMBase_RTCM3-111X").value = 2;
        ge("messageRateRTCMBase_RTCM3-112X").value = 2;
        ge("messageRateRTCMBase_RTCM3-113X").value = 2;
    }
    else if ((platformPrefix == "Facet X5") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "Mosaic-X5"))) {
        ge("messageIntervalRTCMBase_RTCM1005|6").value = 10.0;
        ge("messageIntervalRTCMBase_RTCM1033").value = 10.0;
        ge("messageIntervalRTCMBase_MSM4").value = 2.0;

        ge("messageEnabledRTCMBase_RTCM1005").checked = true;
        ge("messageEnabledRTCMBase_RTCM1033").checked = true;
        ge("messageEnabledRTCMBase_MSM4").checked = true;
    }
}

function useECEFCoordinates() {
    ge("fixedEcefX").value = ecefX;
    ge("fixedEcefY").value = ecefY;
    ge("fixedEcefZ").value = ecefZ;
}
function useGeodeticCoordinates() {
    ge("fixedLatText").value = geodeticLat;
    ge("fixedLongText").value = geodeticLon;
    ge("fixedHAEAPC").value = geodeticAlt;

    $("input[name=markRadio][value=1]").prop('checked', true);
    $("input[name=markRadio][value=2]").prop('checked', false);

    adjustHAE();
}

function startNewLog() {
    websocket.send("startNewLog,1,");
}

// Base Assist: the firmware saves the current position as the fixed base, then resets into Base mode
function baseAssistStart() {
    clearError("baseAssist");
    hide("baseAssistButton");
    show("baseAssistConfirm");
}

function baseAssistCancel() {
    hide("baseAssistConfirm");
    show("baseAssistButton");
}

function baseAssistConfirm() {
    hide("baseAssistConfirm");
    show("baseAssistButton");
    hide("mainPage");
    show("resetInProcess");
    websocket.send("baseAssist,1,");
}

function baseAssistFailed() {
    hide("resetInProcess");
    show("mainPage");
    showError("baseAssist", "No GNSS fix: position not saved");
}

function exitConfig() {
    hide("mainPage");
    show("resetInProcess");

    websocket.send("exitAndReset,1,");
    resetTimeout = setTimeout(exitConfig, 2000);
}

function resetComplete() {
    clearTimeout(resetTimeout);
    hide("mainPage");
    hide("resetInProcess");
    show("resetComplete");
}

function factoryResetComplete() {
    hide("mainPage");
    hide("factoryResetInProcess");
    show("factoryResetComplete");
}

//Called when the ESP32 has confirmed receipt of data over websocket from AP config page
function confirmDataReceipt() {
    //Determine which function sent the original data
    if (sendDataTimeout != null) {
        clearTimeout(sendDataTimeout);
        showSuccess('saveBtn', "Success: All Saved");
    }
    else {
        console.log("Unknown owner of confirmDataReceipt");
    }
    //Now update initialSettings to avoid sending the changes again
    updateInitialSettings();
}


function firmwareUploadStatus(val) {
    ge("firmwareUploadMsg").innerHTML = val;
}

function firmwareUploadComplete() {
    show("firmwareUploadComplete");
    hide("mainPage");
}

function forgetPairedRadios() {
    ge("btnForgetRadiosMsg").innerHTML = "All radios forgotten.";
    ge("peerMACs").innerHTML = "None";
    websocket.send("forgetEspNowPeers,1,");
}

// ESP-NOW pairing: the ESP32 turns ESP-NOW off while Web Config is open (see
// STATE_WEB_CONFIG_NOT_STARTED in States.ino) other than to support pairing from this
// button - requesting a pair (espnowRequestPair,1,) makes the firmware turn ESP-NOW
// back on for the attempt (see ESPNOW.ino), broadcast this unit's MAC, and wait for a
// remote unit to do the same. There's no dedicated "pairing done" message - a newly
// paired MAC just shows up as a regular espnowPeer_ entry in the periodic settings
// refresh Web Config already receives every second, which is what pairingSucceeded()
// below watches for.
var espnowPairingActive = false;
var espnowPairingTimeoutHandle;

// Sparse array indexed by peer slot (espnowPeer_0, espnowPeer_1, ...) - see the
// espnowPeer_ branch in parseIncoming(). Rendered into #peerMACs by renderPairedPeerMacs().
var pairedPeerMacs = [];

function renderPairedPeerMacs() {
    var macList = pairedPeerMacs.filter(function (mac) { return mac; });
    ge("peerMACs").innerHTML = macList.length ? macList.join("<br>") : "None";
}

function pairRadios() {
    if (espnowPairingActive)
        return;

    espnowPairingActive = true;
    clearError('btnPairRadios');
    clearSuccess('btnPairRadios');
    ge("btnPairRadios").disabled = true;
    ge("btnPairRadios").textContent = "Pairing...";

    websocket.send("espnowRequestPair,1,");

    // Give up after 30s so a unit with no partner nearby doesn't leave ESP-NOW
    // enabled (and this button stuck) for the rest of the session - matches the
    // ESP-NOW state machine's own broadcast-and-wait pairing window.
    espnowPairingTimeoutHandle = setTimeout(pairingTimedOut, 30000);
}

function pairingTimedOut() {
    if (!espnowPairingActive)
        return;

    websocket.send("espnowCancelPair,1,");
    espnowPairingActive = false;
    ge("btnPairRadios").disabled = false;
    ge("btnPairRadios").textContent = "Pair Radios";
    showError('btnPairRadios', "No radio found within 30 seconds. Put the other unit into pairing mode too, then try again.");
}

function pairingSucceeded() {
    if (!espnowPairingActive)
        return;

    clearTimeout(espnowPairingTimeoutHandle);
    espnowPairingActive = false;
    ge("btnPairRadios").disabled = false;
    ge("btnPairRadios").textContent = "Pair Radios";
    showSuccess('btnPairRadios', "Paired!");
}

function btnResetProfile() {
    if (confirm("Reset selected profile to factory defaults?") == false)
        return;

    ge("profileActionMsg").innerHTML = "Resetting profile...";
    websocket.send("resetProfile,1,");
}

function btnCopyProfile() {
    if (confirm("Copy selected profile to the next empty profile slot?") == false)
        return;

    ge("profileActionMsg").innerHTML = "Copying profile...";
    websocket.send("copyProfile,1,");
}

function btnDeleteProfile() {
    if (confirm("Delete selected profile? This will remove its saved settings and switch to profile 1.") == false)
        return;

    ge("profileActionMsg").innerHTML = "Deleting profile...";
    websocket.send("deleteProfile,1,");
}

document.addEventListener("DOMContentLoaded", (event) => {

    var radios = document.querySelectorAll('input[name=profileRadio]');
    for (var i = 0, max = radios.length; i < max; i++) {
        radios[i].onclick = function () {
            changeProfile();
        }
    }

    ge("measurementRateHz").addEventListener("change", function () {
        ge("measurementRateSec").value = 1.0 / ge("measurementRateHz").value;
    });

    ge("measurementRateSec").addEventListener("change", function () {
        ge("measurementRateHz").value = 1.0 / ge("measurementRateSec").value;
    });

    ge("baseTypeSurveyIn").addEventListener("change", function () {
        if (ge("baseTypeSurveyIn").checked == true) {
            show("surveyInConfig");
            hide("baseAssistConfig");
            hide("fixedConfig");
        }
    });

    ge("baseTypeAssist").addEventListener("change", function () {
        if (ge("baseTypeAssist").checked == true) {
            show("baseAssistConfig");
            hide("surveyInConfig");
            hide("fixedConfig");
        }
    });

    ge("baseTypeFixed").addEventListener("change", function () {
        if (ge("baseTypeFixed").checked == true) {
            show("fixedConfig");
            hide("baseAssistConfig");
            hide("surveyInConfig");
        }
    });

    ge("fixedBaseCoordinateTypeECEF").addEventListener("change", function () {
        if (ge("fixedBaseCoordinateTypeECEF").checked == true) {
            show("ecefConfig");
            hide("geodeticConfig");
        }
    });

    ge("fixedBaseCoordinateTypeGeo").addEventListener("change", function () {
        if (ge("fixedBaseCoordinateTypeGeo").checked == true) {
            hide("ecefConfig");
            show("geodeticConfig");

            if (platformPrefix == "Facet X5") {
                ge("antennaPhaseCenter").value = 68.5; //Average of L1/L2
            }
            else if (platformPrefix == "Torch") {
                ge("antennaPhaseCenter").value = 129.0; //Average of L1/L2
            }
            else if (platformPrefix == "TX2") {
                ge("antennaPhaseCenter").value = 129.0; //Average of L1/L2
            }
            else if (platformPrefix == "EVK") {
                ge("antennaPhaseCenter").value = 42.0; //Average of L1/L2
            }
            else if (platformPrefix == "Postcard") {
                ge("antennaPhaseCenter").value = 37.5; //Average of L1/L2
            }
            else if (platformPrefix.substring(0, 2) == "FP") {
                ge("antennaPhaseCenter").value = 58.3; //Average of L1/L2
            }
            else {
                ge("antennaPhaseCenter").value = 0.0;
            }
        }
    });

    ge("enableNtripServer").addEventListener("change", function () {
        if (ge("enableNtripServer").checked == true) {
            show("ntripServerConfig");
        }
        else {
            hide("ntripServerConfig");
        }
    });

    ge("enableNtripClient").addEventListener("change", function () {
        if (ge("enableNtripClient").checked == true) {
            show("ntripClientConfig");
        }
        else {
            hide("ntripClientConfig");
        }
    });

    ge("enableFactoryDefaults").addEventListener("change", function () {
        if (ge("enableFactoryDefaults").checked == true) {
            ge("factoryDefaults").disabled = false;
        }
        else {
            ge("factoryDefaults").disabled = true;
        }
    });

    ge("dataPortChannel").addEventListener("change", function () {
        if (platformPrefix.substring(0, 2) == "FP") {
            // Facet FP: the Data Port setting is a GNSS UART with no connector
            hide("dataPortBaudDropdown");
            hide("externalPulseConfig");
        }
        else if (ge("dataPortChannel").value == 0) {
            show("dataPortBaudDropdown");
            hide("externalPulseConfig");
        }
        else if (ge("dataPortChannel").value == 1) {
            hide("dataPortBaudDropdown");
            show("externalPulseConfig");
        }
        else {
            hide("dataPortBaudDropdown");
            hide("externalPulseConfig");
        }
    });

    ge("enableExternalPulse").addEventListener("change", function () {
        if (ge("enableExternalPulse").checked == true) {
            show("externalPulseConfigDetails");
        }
        else {
            hide("externalPulseConfigDetails");
        }
    });

    ge("enableTiltCompensation").addEventListener("change", function () {
        if (ge("enableTiltCompensation").checked == true) {
            show("tiltCompensationDetails");
        }
        else {
            hide("tiltCompensationDetails");
        }
    });

    ge("enableBeeper").addEventListener("change", function () {
        if (ge("enableBeeper").checked == true) {
            show("beeperDetails");
        }
        else {
            hide("beeperDetails");
        }
    });

    ge("enableBaseMotionGuard").addEventListener("change", function () {
        if (ge("enableBaseMotionGuard").checked == true) {
            show("baseMotionGuardDetails");
        }
        else {
            hide("baseMotionGuardDetails");
        }
    });

    ge("enableExternalHardwareEventLogging").addEventListener("change", function () {
        if (ge("enableExternalHardwareEventLogging").checked == true) {
            show("externalEventLoggingDetails");
        }
        else {
            hide("externalEventLoggingDetails");
        }
    });

    ge("enableEspNow").addEventListener("change", function () {
        if (ge("enableEspNow").checked == true) {
            show("radioDetails");
        }
        else {
            hide("radioDetails");
        }
    });

    ge("enableForgetRadios").addEventListener("change", function () {
        if (ge("enableForgetRadios").checked) {
            ge("btnForgetRadios").disabled = false;
        }
        else {
            ge("btnForgetRadios").disabled = true;
        }
    });

    ge("enableLora").addEventListener("change", function () {
        if (ge("enableLora").checked == true) {
            show("loraDetails");
        }
        else {
            hide("loraDetails");
        }
    });

    ge("enableLogging").addEventListener("change", function () {
        showHideLoggingDetails();
    });

    ge("enableLoggingRINEX").addEventListener("change", function () {
        if (ge("enableLoggingRINEX").checked == true) {
            show("enableLoggingRINEXDetails");
        }
        else {
            hide("enableLoggingRINEXDetails");
        }
    });

    ge("enableARPLogging").addEventListener("change", function () {
        if (ge("enableARPLogging").checked == true) {
            show("enableARPLoggingDetails");
        }
        else {
            hide("enableARPLoggingDetails");
        }
    });

    ge("enableCustomGeoidSeparation").addEventListener("change", function () {
        if (ge("enableCustomGeoidSeparation").checked == true) {
            show("customGeoidSeparationDetails");
        }
        else {
            hide("customGeoidSeparationDetails");
        }
    });

    ge("enableAutoFirmwareUpdate").addEventListener("change", function () {
        if (ge("enableAutoFirmwareUpdate").checked == true) {
            show("enableAutomaticFirmwareUpdateDetails");
        }
        else {
            hide("enableAutomaticFirmwareUpdateDetails");
        }
    });

    ge("enableAutoReset").addEventListener("change", function () {
        if (ge("enableAutoReset").checked == true) {
            show("enableAutomaticResetDetails");
        }
        else {
            hide("enableAutomaticResetDetails");
        }
    });

    ge("shutdownNoChargeTimeoutMinutesCheckbox").addEventListener("change", function () {
        if (ge("shutdownNoChargeTimeoutMinutesCheckbox").checked == true) {
            show("shutdownNoChargeTimeoutMinutesDetails");
        }
        else {
            // If the user unchecks the checkbox, set the timeout to zero
            hide("shutdownNoChargeTimeoutMinutesDetails");
            ge("shutdownNoChargeTimeoutMinutes").value = 0;
        }
    });

    ge("fixedAltitude").addEventListener("change", function () {
        adjustHAE();
    });

    ge("antennaHeightM").addEventListener("change", function () {
        adjustHAE();
    });

    ge("antennaPhaseCenter").addEventListener("change", function () {
        adjustHAE();
    });

    ge("fixedHAEAPC").addEventListener("change", function () {
        adjustHAE();
    });

    // Only show/hide the PPP service settings on platforms that have PPP service settings
    // ie - Torch *has* PPP service, but no PPP service settings, so do not allow them to be displayed
    ge("pppMode").addEventListener("change", function () {
        if ((platformPrefix == "TX2") || (platformPrefix == "Postcard") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
            if ((isElementShown("pppSettings") == true)) {
                if (ge("pppMode").value > 0) {
                    show("pppServiceSettings");
                }
                else {
                    hide("pppServiceSettings");
                }
            }
        }
    });

    for (let y = 0; y < numCorrectionsSources; y++) {
        var buttonName = "corrPrioButton" + y;
        ge(buttonName).addEventListener("click", function () {
            corrPrioButtonClick(y);
        });
    }

})

function showHideLoggingDetails() {
    if (platformPrefix == "Facet X5") {
        if (ge("enableLogging").checked) {
            show("enableLoggingDetailsMosaic");
        }
        else {
            hide("enableLoggingDetailsMosaic");
        }
    }
    else if ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "Mosaic-X5")) {
        // Facet FP mosaic: 'Log to SD Card' is the removable card on the ESP32. RINEX goes to the mosaic-X5's
        // internal card and has its own enable, so it is always shown.
        show("enableLoggingDetailsMosaic");
        if (ge("enableLogging").checked) {
            show("enableLoggingDetails");
        }
        else {
            hide("enableLoggingDetails");
        }
    }
    else {
        if (ge("enableLogging").checked) {
            show("enableLoggingDetails");
        }
        else {
            hide("enableLoggingDetails");
        }
    }
}

//Show settings if the dropdown value is above 'Disabled'
function updatePppSettings() {
    // Only show/hide the PPP service settings on platforms that have PPP service settings
    // ie - Torch *has* PPP service, but no PPP service settings, so do not allow them to be displayed
    if ((platformPrefix == "TX2") || (platformPrefix == "Postcard") || ((platformPrefix.substring(0, 2) == "FP") && (facetFPGNSS == "LG290P"))) {
        if (ge("pppMode").value > 0)
            show("pppServiceSettings");
        else
            hide("pppServiceSettings");
    }
}

// Determine if this platform has a LoRa radio
function platformHasLora() {
    if (receivedSettings.includes("enableLora"))
        return true;
    return ((typeof SETTINGS_DEFAULTS !== 'undefined') && SETTINGS_DEFAULTS["enableLora"] &&
        SETTINGS_DEFAULTS["enableLora"].platforms.includes(platformModel));
}

// Determine if a correction source is shown on this platform
// A hidden source keeps its priority so the saved priorities stay complete
function correctionsSourceShown(source) {
    if ((correctionsSourceNames[source] == "LoRa Radio") && (platformHasLora() == false))
        return false;
    return true;
}

// Return the correction sources (indexes) in priority order, highest first
function correctionsSourcesByPriority() {
    var order = [];
    for (let priority = 0; priority < numCorrectionsSources; priority++) {
        for (let source = 0; source < numCorrectionsSources; source++) {
            if (correctionsSourcePriorities[source] == priority)
                order.push(source);
        }
    }
    return order;
}

function updateCorrectionsPriorities() {
    var order = correctionsSourcesByPriority();
    for (let x = 0; x < numCorrectionsSources; x++) {
        var button = ge("corrPrioButton" + x);
        if (x < order.length) {
            button.textContent = correctionsSourceNames[order[x]];
            button.style.display = correctionsSourceShown(order[x]) ? "" : "none";
        }
    }
}

function corrPrioButtonClick(corrButton) {
    // Work on the sources shown on this platform. Hidden sources keep their priority slots.
    var order = correctionsSourcesByPriority();
    var visible = order.filter(source => correctionsSourceShown(source));
    var position = visible.indexOf(order[corrButton]);
    if (position < 0)
        return;

    // Increase priority - swap the selected correction source with the next highest
    if (position > 0) {
        var higher = visible[position - 1];
        visible[position - 1] = visible[position];
        visible[position] = higher;
    }
    // If already the highest priority, make it lowest
    else {
        visible.push(visible.shift());
    }

    // Give the shown sources the slots not held by hidden sources, in their new order
    var next = 0;
    for (let priority = 0; priority < order.length; priority++) {
        if (correctionsSourceShown(order[priority]))
            correctionsSourcePriorities[visible[next++]] = priority;
    }

    updateCorrectionsPriorities();
}

function addECEF() {
    errorCount = 0;

    nicknameECEF.value = removeBadChars(nicknameECEF.value);

    checkElementString("nicknameECEF", 1, 49, "Must be 1 to 49 characters", "collapseBaseConfig");
    checkElementValue("fixedEcefX", -7000000, 7000000, "Must be -7000000 to 7000000", "collapseBaseConfig");
    checkElementValue("fixedEcefY", -7000000, 7000000, "Must be -7000000 to 7000000", "collapseBaseConfig");
    checkElementValue("fixedEcefZ", -7000000, 7000000, "Must be -7000000 to 7000000", "collapseBaseConfig");

    if (errorCount == 0) {
        //Check name against the list
        var index = 0;
        for (; index < recordsECEF.length; ++index) {
            var parts = recordsECEF[index].split(' ');
            if (ge("nicknameECEF").value == parts[0]) {
                recordsECEF[index] = nicknameECEF.value + ' ' + fixedEcefX.value + ' ' + fixedEcefY.value + ' ' + fixedEcefZ.value;
                break;
            }
        }
        if (index == recordsECEF.length)
            recordsECEF.push(nicknameECEF.value + ' ' + fixedEcefX.value + ' ' + fixedEcefY.value + ' ' + fixedEcefZ.value);
    }

    updateECEFList();
}

function deleteECEF() {

    var val = ge("StationCoordinatesECEF").value;
    if (val > "") {
        var parts = recordsECEF[val].split(' ');
        var nickName = parts[0];

        if (confirm("Delete location " + nickName + "?") == true) {
            recordsECEF.splice(val, 1);
        }
    }
    updateECEFList();
}

function loadECEF() {
    var val = ge("StationCoordinatesECEF").value;
    if (val > "") {
        var parts = recordsECEF[val].split(' ');
        ge("fixedEcefX").value = parts[1];
        ge("fixedEcefY").value = parts[2];
        ge("fixedEcefZ").value = parts[3];
        ge("nicknameECEF").value = parts[0];
        clearError("fixedEcefX");
        clearError("fixedEcefY");
        clearError("fixedEcefZ");
        clearError("nicknameECEF");
    }
}

//Based on recordsECEF array, update and monospace HTML list
function updateECEFList() {
    ge("StationCoordinatesECEF").length = 0;

    if (recordsECEF.length == 0) {
        hide("StationCoordinatesECEF");
        nicknameECEFText.innerHTML = "No coordinates stored";
    }
    else {
        show("StationCoordinatesECEF");
        nicknameECEFText.innerHTML = "Nickname: X/Y/Z";
        if (recordsECEF.length < 5)
            ge("StationCoordinatesECEF").size = recordsECEF.length;
    }

    for (let index = 0; index < recordsECEF.length; ++index) {
        var option = document.createElement('option');
        option.text = recordsECEF[index];
        option.value = index;
        ge("StationCoordinatesECEF").add(option);
    }

    $("#StationCoordinatesECEF option").each(function () {
        var parts = $(this).text().split(' ');
        var nickname = parts[0].substring(0, 19);
        $(this).text(nickname + ': ' + parts[1] + ' ' + parts[2] + ' ' + parts[3]).text;
    });
}

function addGeodetic() {
    errorCount = 0;

    nicknameGeodetic.value = removeBadChars(nicknameGeodetic.value);

    checkElementString("nicknameGeodetic", 1, 49, "Must be 1 to 49 characters", "collapseBaseConfig");
    checkLatLong();
    checkElementValue("fixedAltitude", -11034, 8849, "Must be -11034 to 8849", "collapseBaseConfig");
    checkElementValue("antennaHeightM", -15, 15, "Must be -15 to 15", "collapseInstrumentConfig");
    checkElementValue("antennaPhaseCenter", -200.0, 200.0, "Must be -200.0 to 200.0", "collapseInstrumentConfig");

    if (errorCount == 0) {
        //Check name against the list
        var index = 0;
        for (; index < recordsGeodetic.length; ++index) {
            var parts = recordsGeodetic[index].split(' ');
            if (ge("nicknameGeodetic").value == parts[0]) {
                recordsGeodetic[index] = nicknameGeodetic.value + ' ' + fixedLatText.value + ' ' + fixedLongText.value + ' ' + fixedAltitude.value + ' ' + antennaHeightM.value + ' ' + antennaPhaseCenter.value;
                break;
            }
        }
        if (index == recordsGeodetic.length)
            recordsGeodetic.push(nicknameGeodetic.value + ' ' + fixedLatText.value + ' ' + fixedLongText.value + ' ' + fixedAltitude.value + ' ' + antennaHeightM.value + ' ' + antennaPhaseCenter.value);
    }

    updateGeodeticList();
}

function deleteGeodetic() {
    var val = ge("StationCoordinatesGeodetic").value;
    if (val > "") {
        var parts = recordsGeodetic[val].split(' ');
        var nickName = parts[0];

        if (confirm("Delete location " + nickName + "?") == true) {
            recordsGeodetic.splice(val, 1);
        }
    }
    updateGeodeticList();
}

function adjustHAE() {

    var haeMethod = document.querySelector('input[name=markRadio]:checked').value;
    var hae;
    if (haeMethod == 1) {
        ge("fixedHAEAPC").disabled = false;
        ge("fixedAltitude").disabled = true;
        hae = Number(ge("fixedHAEAPC").value) - (Number(ge("antennaHeightM").value) + Number(ge("antennaPhaseCenter").value) / 1000);
        ge("fixedAltitude").value = hae.toFixed(4); //Match the 4 decimal places (0.1mm) the firmware stores
    }
    else {
        ge("fixedHAEAPC").disabled = true;
        ge("fixedAltitude").disabled = false;
        hae = Number(ge("fixedAltitude").value) + (Number(ge("antennaHeightM").value) + Number(ge("antennaPhaseCenter").value) / 1000);
        ge("fixedHAEAPC").value = hae.toFixed(4);
    }
}

function loadGeodetic() {
    var val = ge("StationCoordinatesGeodetic").value;
    if (val > "") {
        var parts = recordsGeodetic[val].split(' ');
        var numParts = parts.length;
        if (numParts >= 6) {
            var latParts = (numParts - 4) / 2;
            ge("nicknameGeodetic").value = parts[0];
            ge("fixedLatText").value = parts[1];
            if (latParts > 1) {
                for (let moreParts = 1; moreParts < latParts; moreParts++) {
                    ge("fixedLatText").value += ' ' + parts[moreParts + 1];
                }
            }
            ge("fixedLongText").value = parts[1 + latParts];
            if (latParts > 1) {
                for (let moreParts = 1; moreParts < latParts; moreParts++) {
                    ge("fixedLongText").value += ' ' + parts[moreParts + 1 + latParts];
                }
            }
            ge("fixedAltitude").value = parts[numParts - 3];
            ge("antennaHeightM").value = parts[numParts - 2];
            ge("antennaPhaseCenter").value = parts[numParts - 1];

            $("input[name=markRadio][value=1]").prop('checked', false);
            $("input[name=markRadio][value=2]").prop('checked', true);

            adjustHAE();

            clearError("nicknameGeodetic");
            clearError("fixedLatText");
            clearError("fixedLongText");
            clearError("fixedAltitude");
            clearError("antennaHeightM");
            clearError("antennaPhaseCenter");
        }
        else {
            console.log("stationGeodetic split error");
        }
    }
}

//Based on recordsGeodetic array, update and monospace HTML list
function updateGeodeticList() {
    ge("StationCoordinatesGeodetic").length = 0;

    if (recordsGeodetic.length == 0) {
        hide("StationCoordinatesGeodetic");
        nicknameGeodeticText.innerHTML = "No coordinates stored";
    }
    else {
        show("StationCoordinatesGeodetic");
        nicknameGeodeticText.innerHTML = "Nickname: Lat/Long/Alt";
        if (recordsGeodetic.length < 5)
            ge("StationCoordinatesGeodetic").size = recordsGeodetic.length;
    }

    for (let index = 0; index < recordsGeodetic.length; ++index) {
        var option = document.createElement('option');
        option.text = recordsGeodetic[index];
        option.value = index;
        ge("StationCoordinatesGeodetic").add(option);
    }

    $("#StationCoordinatesGeodetic option").each(function () {
        var parts = $(this).text().split(' ');
        var nickname = parts[0].substring(0, 19);

        if (parts.length >= 7) {
            $(this).text(nickname + ': ' + parts[1] + ' ' + parts[2] + ' ' + parts[3]
                + ' ' + parts[4] + ' ' + parts[5] + ' ' + parts[6]
                + ' ' + parts[7]).text;
        }
        else {
            $(this).text(nickname + ': ' + parts[1] + ' ' + parts[2] + ' ' + parts[3]).text;
        }

    });
}

function removeBadChars(val) {
    val = val.split(' ').join('');
    val = val.split(',').join('');
    val = val.split('\\').join('');
    return (val);
}

function getFileList() {
    if (showingFileList == false) {
        showingFileList = true;

        //If the tab was just opened, create table from scratch
        ge("fileManagerTable").innerHTML = "<table><tr align='left'><th>Name</th><th>Size</th><td><input type='checkbox' id='fileSelectAll' class='form-check-input fileManagerCheck' onClick='fileManagerToggle()'></td></tr></tr></table>";
        fileTableText = "";

        var xmlhttp = new XMLHttpRequest();
        xmlhttp.open("GET", "/listfiles", false);
        xmlhttp.send();

        parseIncoming(xmlhttp.responseText); //Process CSV data into HTML

        ge("fileManagerTable").innerHTML += fileTableText;
    }
    else {
        showingFileList = false;
    }
}

//Called when user clicks the Message Rates button
function getMessageList() {
    if (obtainedMessageList == false) {
        obtainedMessageList = true;

        ge("messageList").innerHTML = "";
        messageText = "";
        savedMessageNames.length = 0;
        savedMessageValues.length = 0;
        savedCheckboxNames.length = 0;
        savedCheckboxValues.length = 0;

        var xmlhttp = new XMLHttpRequest();
        xmlhttp.open("GET", "/listMessages", false);
        xmlhttp.send();

        parseIncoming(xmlhttp.responseText); //Process CSV data into HTML

        ge("messageList").innerHTML += messageText;

        // Reprocess any saved message names and values - i.e. the values for the NMEA stream dropdowns
        for (let x = 0; x < savedMessageNames.length; x++) {
            ge(savedMessageNames[x]).value = savedMessageValues[x];
        }

        // Reprocess any saved checkbox names and values - i.e. the values for the RTCM enabled checkboxes
        for (let x = 0; x < savedCheckboxNames.length; x++) {
            if (savedCheckboxValues[x] == "true") {
                ge(savedCheckboxNames[x]).checked = true;
            }
            else if (savedCheckboxValues[x] == "false") {
                ge(savedCheckboxNames[x]).checked = false;
            }
            else {
                console.log("getMessageList Issue with ID: " + savedCheckboxNames[x]);
            }
        }
    }
}

//Get the Base message rates
//We (currently) don't include savedMessageNames/Values here as only the mosaic-X5
//NMEA streams need those, and those are covered by getMessageList
function getMessageListBase() {
    if (obtainedMessageListBase == false) {
        obtainedMessageListBase = true;

        ge("messageListBase").innerHTML = "";
        messageText = "";
        savedCheckboxNames = [];
        savedCheckboxValues = [];

        var xmlhttp = new XMLHttpRequest();
        xmlhttp.open("GET", "/listMessagesBase", false);
        xmlhttp.send();

        parseIncoming(xmlhttp.responseText); //Process CSV data into HTML

        ge("messageListBase").innerHTML += messageText;

        // Reprocess any saved checkbox names and values - i.e. the values for the RTCM enabled checkboxes
        for (let x = 0; x < savedCheckboxNames.length; x++) {
            if (savedCheckboxValues[x] == "true") {
                ge(savedCheckboxNames[x]).checked = true;
            }
            else if (savedCheckboxValues[x] == "false") {
                ge(savedCheckboxNames[x]).checked = false;
            }
            else {
                console.log("getMessageListBase issue with ID: " + savedCheckboxNames[x]);
            }
        }
    }
}

function fileManagerDownload() {
    selectedFiles = document.querySelectorAll('input[name=fileID]:checked');
    numberOfFilesSelected = document.querySelectorAll('input[name=fileID]:checked').length;
    fileNumber = 0;
    sendFile(); //Start first send
}

function sendFile() {
    if (fileNumber == numberOfFilesSelected) return;
    var urltocall = "/file?name=" + selectedFiles[fileNumber].id + "&action=download";
    console.log(urltocall);
    window.location.href = urltocall;

    fileNumber++;
}

function fileManagerToggle() {
    var checkboxes = document.querySelectorAll('input[name=fileID]');
    for (var i = 0, n = checkboxes.length; i < n; i++) {
        checkboxes[i].checked = ge("fileSelectAll").checked;
    }
}

function fileManagerDelete() {
    selectedFiles = document.querySelectorAll('input[name=fileID]:checked');

    if (confirm("Delete " + selectedFiles.length + " files?") == false) {
        return;
    }

    for (let x = 0; x < selectedFiles.length; x++) {
        var urltocall = "/file?name=" + selectedFiles[x].id + "&action=delete";
        var xmlhttp = new XMLHttpRequest();

        xmlhttp.open("GET", urltocall, false);
        xmlhttp.send();
    }

    //Refresh file list
    showingFileList = false;
    getFileList();
}

function uploadFile() {
    var file = ge("file1").files[0];
    var formdata = new FormData();
    formdata.append("file1", file);
    var ajax = new XMLHttpRequest();
    ajax.upload.addEventListener("progress", progressHandler, false);
    ajax.addEventListener("load", completeHandler, false);
    ajax.addEventListener("error", errorHandler, false);
    ajax.addEventListener("abort", abortHandler, false);
    ajax.open("POST", "/uploadFile");
    ajax.send(formdata);
}
function progressHandler(event) {
    var percent = (event.loaded / event.total) * 100;
    ge("progressBar").value = Math.round(percent);
    ge("uploadStatus").innerHTML = Math.round(percent) + "% uploaded...";
    if (percent >= 100) {
        ge("uploadStatus").innerHTML = "Please wait, writing file to filesystem";
    }
}
function completeHandler(event) {
    ge("uploadStatus").innerHTML = "Upload Complete";
    ge("progressBar").value = 0;

    //Refresh file list
    showingFileList = false;
    getFileList();
}
function errorHandler(event) {
    ge("uploadStatus").innerHTML = "Upload Failed";
}
function abortHandler(event) {
    ge("uploadStatus").innerHTML = "Upload Aborted";
}

function tcpClientBoxes() {
    if (ge("enableTcpClient").checked == true) {
        show("tcpClientConfig");
    }
    else {
        hide("tcpClientConfig");
        ge("tcpClientPort").value = 2948;
    }
}

function tcpServerBoxes() {
    if (ge("enableTcpServer").checked == true) {
        show("tcpServerConfig");
    }
    else {
        hide("tcpServerConfig");
        ge("tcpServerPort").value = 2948;
    }
}

function udpBoxes() {
    if (ge("enableUdpServer").checked == true) {
        show("udpSettingsConfig");
    }
    else {
        hide("udpSettingsConfig");
        ge("udpServerPort").value = 10110;
    }
}

function dhcpEthernet() {
    if (ge("ethernetDHCP").checked == true) {
        hide("fixedIPSettingsConfigEthernet");
    }
    else {
        show("fixedIPSettingsConfigEthernet");
    }
}

function networkCount() {
    var count = 0;

    var wifiNetworks = document.querySelectorAll('input[id^=wifiNetwork][id$=SSID]');
    for (let x = 0; x < wifiNetworks.length; x++) {
        if (wifiNetworks[x].value.length > 0)
            count++;
    }

    return (count);
}

function checkNewFirmware() {
    if (ge("btnCheckNewFirmware").innerHTML == "Check for Updates") {
        if ((platformPrefix != "EVK") && (networkCount() == 0)) {
            showMsgError('firmwareCheckNewMsg', "WiFi list is empty");
            return;
        }

        ge("btnCheckNewFirmware").disabled = true;
        showMsg('firmwareCheckNewMsg', "Connecting to network", false);

        var settingCSV = "";

        //Send current WiFi SSID and PWs
        var clsElements = document.querySelectorAll('input[id^=wifiNetwork]');
        for (let x = 0; x < clsElements.length; x++) {
            settingCSV += clsElements[x].id + "," + clsElements[x].value + ",";
        }

        if (ge("enableRCFirmware").checked == true)
            settingCSV += "enableRcFirmware,true,";
        else
            settingCSV += "enableRcFirmware,false,";

        settingCSV += "checkNewFirmware,1,";

        //console.log("Firmware sending: " + settingCSV);
        websocket.send(settingCSV);

        checkNewFirmwareTimeout = setTimeout(checkNewFirmware, 2000);
    }
    else if (ge("btnCheckNewFirmware").innerHTML.startsWith("Begin Update")) {
        getNewFirmware();
    }
}

function setTooltip(id, text) {
    const el = ge(id);
    el.setAttribute("title", text);
    bootstrap.Tooltip.getInstance(el)?.setContent({ '.tooltip-inner': text });
}

// Look up the geoid separation at the current position from the NGS API
// Scan for the WiFi networks the device can see
var wifiScanTimeout;
var wifiScanRetries = 0;
function wifiScan() {
    ge("btnWifiScan").disabled = true;
    hide("wifiScanListDiv");
    showMsg('wifiScanMsg', "Scanning", false);
    wifiScanRetries = 0;
    websocket.send("wifiScan,1,");

    clearTimeout(wifiScanTimeout);
    wifiScanTimeout = setTimeout(function () {
        wifiScanError("No response");
    }, 15000);
}

// Results: <entry>;<entry>;... with each entry <SSID in hex>:<RSSI>:<1 if open>
function wifiScanResults(val) {
    clearTimeout(wifiScanTimeout);
    ge("btnWifiScan").disabled = false;

    var list = ge("wifiScanList");
    list.innerHTML = "";
    var option = document.createElement("option");
    option.value = "";
    option.text = "Select a network";
    list.add(option);

    var entries = (val.length > 0) ? val.split(";") : [];
    for (let x = 0; x < entries.length; x++) {
        var fields = entries[x].split(":");
        if (fields.length < 3)
            continue;
        var bytes = new Uint8Array(fields[0].length / 2);
        for (let i = 0; i < bytes.length; i++)
            bytes[i] = parseInt(fields[0].substr(i * 2, 2), 16);
        var ssid = new TextDecoder().decode(bytes);
        var rssi = parseInt(fields[1]);
        var signal = (rssi >= -60) ? "strong" : ((rssi >= -75) ? "good" : "weak");
        option = document.createElement("option");
        option.value = ssid;
        option.text = ssid + " (" + signal + ", " + rssi + "dBm" + ((fields[2] == "1") ? ", open" : "") + ")";
        list.add(option);
    }

    if (list.options.length <= 1) {
        showMsgError('wifiScanMsg', "No networks found. The device supports 2.4GHz networks only.");
        return;
    }
    clearMsg('wifiScanMsg');
    show("wifiScanListDiv");
}

function wifiScanError(val) {
    // The device is busy connecting: try again shortly
    if ((val == "Busy") && (wifiScanRetries < 5)) {
        wifiScanRetries++;
        setTimeout(function () { websocket.send("wifiScan,1,"); }, 3000);
        return;
    }
    clearTimeout(wifiScanTimeout);
    ge("btnWifiScan").disabled = false;
    showMsgError('wifiScanMsg', (val == "Busy") ? "WiFi busy, try again" : val);
}

// Put the selected network in the first empty SSID, or the one already holding it
function wifiScanSelect() {
    var ssid = ge("wifiScanList").value;
    if (ssid == "")
        return;

    var slot = -1;
    for (let x = 0; x < 4; x++) {
        if (ge("wifiNetwork_" + x + "SSID").value == ssid) {
            slot = x;
            break;
        }
    }
    for (let x = 0; (slot < 0) && (x < 4); x++) {
        if (ge("wifiNetwork_" + x + "SSID").value == "")
            slot = x;
    }
    if (slot < 0) {
        showMsgError('wifiScanMsg', "All 4 SSIDs are in use. Clear one, then pick the network again.");
        return;
    }

    ge("wifiNetwork_" + slot + "SSID").value = ssid;
    ge("wifiNetwork_" + slot + "Password").focus();
    showMsg('wifiScanMsg', "Added as SSID " + (slot + 1) + ". Enter its password, then Save.", false);
}

var geoidLookupTimeout;
var geoidLookupUsingGrid = false;
function geoidLookup() {
    geoidLookupUsingGrid = false;
    if (networkCount() == 0) {
        showMsgError('geoidLookupMsg', "WiFi list is empty");
        return;
    }

    ge("btnGeoidLookup").disabled = true;
    showMsg('geoidLookupMsg', "Connecting to network", false);

    // Send the current WiFi SSIDs and passwords, as the firmware check does
    var settingCSV = "";
    var clsElements = document.querySelectorAll('input[id^=wifiNetwork]');
    for (let x = 0; x < clsElements.length; x++) {
        settingCSV += clsElements[x].id + "," + clsElements[x].value + ",";
    }
    settingCSV += "geoidLookup,1,";
    websocket.send(settingCSV);

    // The device answers within its WiFi connect timeout plus the lookup itself
    clearTimeout(geoidLookupTimeout);
    geoidLookupTimeout = setTimeout(function () {
        geoidLookupError("No response");
    }, 60000);
}

// Look up the geoid separation at the current position in the device's GEOID18 lookup table
function geoidLookupInternal() {
    geoidLookupUsingGrid = true;
    ge("btnGeoidLookupInternal").disabled = true;
    showMsg('geoidLookupMsg', "Looking up the geoid separation", false);
    websocket.send("geoidLookupInternal,1,");

    clearTimeout(geoidLookupTimeout);
    geoidLookupTimeout = setTimeout(function () {
        geoidLookupError("No response");
    }, 10000);
}

function geoidLookupResult(val) {
    clearTimeout(geoidLookupTimeout);
    ge("btnGeoidLookup").disabled = false;
    ge("btnGeoidLookupInternal").disabled = false;
    ge("customGeoidSeparation").value = val;
    ge("enableCustomGeoidSeparation").checked = true;
    ge("enableCustomGeoidSeparation").dispatchEvent(new CustomEvent('change'));
    showMsg('geoidLookupMsg', "Geoid separation: " + val + " m. Saved to the device.", false);
}

function geoidLookupError(val) {
    clearTimeout(geoidLookupTimeout);
    ge("btnGeoidLookup").disabled = false;
    ge("btnGeoidLookupInternal").disabled = false;
    var messages = {
        "No Fix": "No GNSS fix. Try again once the device has a position.",
        "No WiFi": "WiFi list is empty",
        "No Internet": "No internet",
        "No Server": "Geoid server not available",
        "Outside Coverage": geoidLookupUsingGrid
            ? "This position is outside the lookup table. Try Look Up Online, or enter the separation manually."
            : "No NGS geoid model covers this position. Enter the separation manually.",
        "Not Supported": "Not supported on this device",
    };
    showMsgError('geoidLookupMsg', messages[val] ? messages[val] : val);
}

function checkingNewFirmware() {
    clearTimeout(checkNewFirmwareTimeout);
    console.log("Clearing timeout for checkNewFirmwareTimeout");

    showMsg('firmwareCheckNewMsg', "Checking firmware version");
}

// Given a firmware version string such as "SGLI|S:3.4>3.5;G:2.1.0>2.1.1;", show the appropriate update messages and progress bars for each subsystem
function newSubsystemFirmware(firmwareVersion) {
    clearMsg('firmwareCheckNewMsg');
    firmwareUpdateCount = 0;
    var networkErrors = {
        "NO_WIFI": "WiFi list is empty",
        "WIFI_NOT_FOUND": "WiFi network not found. Check the SSID; the device supports 2.4GHz networks only.",
        "WIFI_CONNECT_FAILED": "Could not join the WiFi network. Check the password.",
        "NO_INTERNET": "Could not reach the internet",
    };
    if (firmwareVersion in networkErrors) {
        showMsgError('firmwareCheckNewMsg', networkErrors[firmwareVersion]);
        hide("espUpdateFirmwareDiv");
        hide("gnssFirmwareUpdateDiv");
        hide("loraFirmwareUpdateDiv");
        hide("imuFirmwareUpdateDiv");
        ge("btnCheckNewFirmware").disabled = false;
        return;
    }
    else if (firmwareVersion == "NO_SERVER") {
        showMsgError('firmwareCheckNewMsg', "Firmware server not available. Try again later.");
        hide("espUpdateFirmwareDiv");
        hide("gnssFirmwareUpdateDiv");
        hide("loraFirmwareUpdateDiv");
        hide("imuFirmwareUpdateDiv");
        ge("btnCheckNewFirmware").disabled = false;
        return;
    }
    else if (firmwareVersion == "CURRENT") {
        showMsg('firmwareCheckNewMsg', "Firmware is up to date");
        hide("espUpdateFirmwareDiv");
        hide("gnssFirmwareUpdateDiv");
        hide("loraFirmwareUpdateDiv");
        hide("imuFirmwareUpdateDiv");
        ge("btnCheckNewFirmware").disabled = false;
        return;
    }

    const firmwareParts = firmwareVersion.split('|');
    const subsystemLetters = firmwareParts[0];
    const subsystemVersions = {};
    if (firmwareParts.length > 1) {
        const versionParts = firmwareParts[1].split(';');
        for (const versionPart of versionParts) {
            if (versionPart.length == 0)
                continue;

            const letterAndVersions = versionPart.split(':');
            if (letterAndVersions.length != 2)
                continue;

            const versions = letterAndVersions[1].split('>');
            if (versions.length == 2)
                subsystemVersions[letterAndVersions[0]] = { current: versions[0], update: versions[1] };
        }
    }

    showMsg('firmwareCheckNewMsg', "New update available!");
    setTooltip("firmwareUpdateBubble", "Update the subsystems with the latest firmware");

    const subsystems = [
        { letter: "I", name: "IMU", div: "imuFirmwareUpdateDiv", bar: "imuFirmwareUpdateProgressBar", msg: "imuFirmwareUpdateReadyMsg" },
        { letter: "L", name: "LoRa", div: "loraFirmwareUpdateDiv", bar: "loraFirmwareUpdateProgressBar", msg: "loraFirmwareUpdateReadyMsg" },
        { letter: "G", name: "GNSS", div: "gnssFirmwareUpdateDiv", bar: "gnssFirmwareUpdateProgressBar", msg: "gnssFirmwareUpdateReadyMsg" },
        { letter: "S", name: "ESP32", div: "espUpdateFirmwareDiv", bar: "espUpdateFirmwareProgressBar", msg: "espUpdateFirmwareReadyMsg" },
    ];

    for (const s of subsystems) {
        if (subsystemLetters.includes(s.letter)) {
            show(s.div);
            ge(s.bar).value = 0;
            clearMsg(s.msg);
            if (subsystemVersions[s.letter])
                showMsg(s.msg, "Ready to update from " + subsystemVersions[s.letter].current + " to " + subsystemVersions[s.letter].update);
            else
                showMsg(s.msg, s.name + " ready to update");
            firmwareUpdateCount++;
        } else {
            hide(s.div);
            clearMsg(s.msg);
        }
    }

    ge("btnCheckNewFirmware").innerHTML = firmwareUpdateCount == 1 ? "Begin Update" : "Begin Updates";
    ge("btnCheckNewFirmware").disabled = false;
}

function getNewFirmware() {

    if ((platformPrefix != "EVK") && (networkCount() == 0)) {
        showMsgError('firmwareCheckNewMsg', "WiFi list is empty");
        hide("espUpdateFirmwareDiv");
        hide("gnssFirmwareUpdateDiv");
        hide("loraFirmwareUpdateDiv");
        hide("imuFirmwareUpdateDiv");
        ge("btnCheckNewFirmware").disabled = false; // Enable the button
        return;
    }

    ge("btnCheckNewFirmware").disabled = true; // Disable the button during firmware update

    clearMsg('firmwareCheckNewMsg');

    if (ge("espUpdateFirmwareDiv").style.display === "block") // Visible
        showMsg('espUpdateFirmwareReadyMsg', "Getting new firmware");
    if (ge("gnssFirmwareUpdateDiv").style.display === "block") // Visible
        showMsg('gnssFirmwareUpdateReadyMsg', "Getting new firmware");
    if (ge("loraFirmwareUpdateDiv").style.display === "block") // Visible
        showMsg('loraFirmwareUpdateReadyMsg', "Getting new firmware");
    if (ge("imuFirmwareUpdateDiv").style.display === "block") // Visible
        showMsg('imuFirmwareUpdateReadyMsg', "Getting new firmware");

    var settingCSV = "";

    //Send current WiFi SSID and PWs
    var clsElements = document.querySelectorAll('input[id^=wifiNetwork]');
    for (let x = 0; x < clsElements.length; x++) {
        settingCSV += clsElements[x].id + "," + clsElements[x].value + ",";
    }
    settingCSV += "getNewFirmware,1,";

    console.log("getNewFirmware sending: " + settingCSV);
    websocket.send(settingCSV);

    getNewFirmwareTimeout = setTimeout(getNewFirmware, 2000);
}

function gettingNewFirmware(val) {
    if (val == "1") {
        clearTimeout(getNewFirmwareTimeout);
    }
    else if (val == "ERROR") {
        hide("espUpdateFirmwareDiv");
        hide("gnssFirmwareUpdateDiv");
        hide("loraFirmwareUpdateDiv");
        hide("imuFirmwareUpdateDiv");
        ge("btnCheckNewFirmware").innerHTML = firmwareUpdateCount == 1 ? "Begin Update" : "Begin Updates";
        ge("btnCheckNewFirmware").disabled = false; // Re-enable the button
        showMsg('firmwareCheckNewMsg', "Error getting new firmware", true);
    }
}

// Firmware update status text is either a percent number or a status/error string.
// Treat outright failures and "not yet supported" subsystems as errors (shown in red).
function isFirmwareStatusError(statusText) {
    const lower = statusText.toLowerCase();
    return lower.includes("failed") || lower.includes("not yet supported");
}

// Seconds left in the current firmware update, sent before each percent, -1 when unknown
var firmwareSecondsLeft = -1;

// Match firmwareUpdateFormatTime() in the firmware
function formatFirmwareTimeLeft(seconds) {
    if (seconds < 60)
        return "less than a minute";
    const minutes = Math.floor((seconds + 30) / 60);
    return "about " + minutes + " minute" + (minutes == 1 ? "" : "s");
}

// Show a percent with the time left, or a status/error string
function otaFirmwareStatus(msgId, barId, percentComplete) {
    clearTimeout(getNewFirmwareTimeout);

    const percentNumber = Number(percentComplete);
    if (Number.isNaN(percentNumber))
        showMsg(msgId, percentComplete, isFirmwareStatusError(percentComplete));
    else {
        var text = percentComplete + "% complete";
        if ((firmwareSecondsLeft >= 0) && (percentNumber < 100))
            text += ", " + formatFirmwareTimeLeft(firmwareSecondsLeft) + " left";
        showMsg(msgId, text);
        ge(barId).value = percentNumber;
    }
    firmwareSecondsLeft = -1;
}

function espOtaFirmwareStatus(percentComplete) {
    otaFirmwareStatus('espUpdateFirmwareReadyMsg', "espUpdateFirmwareProgressBar", percentComplete);
}

function gnssOtaFirmwareStatus(percentComplete) {
    otaFirmwareStatus('gnssFirmwareUpdateReadyMsg', "gnssFirmwareUpdateProgressBar", percentComplete);
}

function loraOtaFirmwareStatus(percentComplete) {
    otaFirmwareStatus('loraFirmwareUpdateReadyMsg', "loraFirmwareUpdateProgressBar", percentComplete);
}

function imuOtaFirmwareStatus(percentComplete) {
    otaFirmwareStatus('imuFirmwareUpdateReadyMsg', "imuFirmwareUpdateProgressBar", percentComplete);
}

function firmwareUpdateComplete() {
    clearTimeout(getNewFirmwareTimeout);
    showMsg('firmwareCheckNewMsg', "Update complete, system resetting");
    firmwareUploadComplete();
}

function firmwareUpdateFailed(message) {
    clearTimeout(getNewFirmwareTimeout);
    ge("btnCheckNewFirmware").disabled = false;
    showMsg('firmwareCheckNewMsg', message, true);
}

//Given a user's string, try to identify the type and return the coordinate in DD.ddddddddd format
function identifyInputType(userEntry) {
    var coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN;
    var dashCount = 0;
    var spaceCount = 0;
    var decimalCount = 0;
    var lengthOfLeadingNumber = 0;
    convertedCoordinate = 0.0; //Clear what is given to us

    //Accept the symbol formats that are offered for display: DD°MM.mmmmmmm' and DD°MM'SS.ssssss"
    //Matches the firmware's coordinateIdentifyInputType(). Runs of spaces are reduced to one.
    userEntry = String(userEntry);
    var symbolFound = /[°'"]/.test(userEntry);
    userEntry = userEntry.replace(/[°']/g, ' ').replace(/"/g, '').replace(/ +/g, ' ').trim();

    //Scan entry for invalid chars
    //A valid entry has only numbers, -, ' ', and .
    for (var x = 0; x < userEntry.length; x++) {

        if (isdigit(userEntry[x]) == true) {
            if (decimalCount == 0) lengthOfLeadingNumber++
        }
        else if (userEntry[x] == '-') dashCount++; //All good
        else if (userEntry[x] == ' ') spaceCount++; //All good
        else if (userEntry[x] == '.') decimalCount++; //All good
        else return (CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN); //String contains invalid character
    }

    // Seven possible entry types
    // DD.dddddd
    // DDMM.mmmmmmm
    // DD MM.mmmmmmm
    // DD-MM.mmmmmmm
    // DDMMSS.ssssss
    // DD MM SS.ssssss
    // DD-MM-SS.ssssss

    if (decimalCount > 1) return (CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN); //Just no. 40.09033470 is valid.
    if (spaceCount > 2) return (CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN); //Only 0, 1, or 2 allowed. 40 05 25.2049 is valid.
    if (dashCount > 3) return (CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN); //Only 0, 1, 2, or 3 allowed. -105-11-05.1629 is valid.
    if (lengthOfLeadingNumber > 7) return (CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN); //Only 7 or fewer. -1051105.188992 (DDDMMSS or DDMMSS) is valid

    var negativeSign = false;
    if (userEntry[0] == '-') {
        userEntry = setCharAt(userEntry, 0, ''); //Remove leading space
        negativeSign = true;
        dashCount--; //Use dashCount as the internal dashes only, not the leading negative sign
    }

    if ((spaceCount == 0) && (dashCount == 0) && ((lengthOfLeadingNumber == 7) || (lengthOfLeadingNumber == 6))) //DDMMSS.ssssss
    {
        coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS;

        var intPortion = Math.trunc(Number(userEntry)); //Get DDDMMSS
        var decimal = Math.trunc(intPortion / 10000); //Get DDD
        intPortion -= (decimal * 10000);
        var minutes = Math.trunc(intPortion / 100); //Get MM

        //Find '.'
        if (userEntry.indexOf('.') == -1)
            coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS_NO_DECIMAL;

        var seconds = userEntry; //Get DDDMMSS.ssssss
        seconds -= (decimal * 10000); //Remove DDD
        seconds -= (minutes * 100); //Remove MM
        convertedCoordinate = decimal + (minutes / 60.0) + (seconds / 3600.0);
        if (negativeSign == true) {
            convertedCoordinate *= -1.0;
        }
    }
    else if (spaceCount == 0 && dashCount == 0 && (lengthOfLeadingNumber == 5 || lengthOfLeadingNumber == 4)) //DDMM.mmmmmmm
    {
        coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DDMM;

        var intPortion = Math.trunc(userEntry); //Get DDDMM
        var decimal = Math.trunc(intPortion / 100); //Get DDD
        intPortion -= (decimal * 100);
        var minutes = userEntry; //Get DDDMM.mmmmmmm
        minutes -= (decimal * 100); //Remove DDD
        convertedCoordinate = decimal + (minutes / 60.0);
        if (negativeSign == true) {
            convertedCoordinate *= -1.0;
        }
    }

    else if (dashCount == 1) //DD-MM.mmmmmmm
    {
        coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_DASH;

        var data = userEntry.split('-');
        var decimal = Number(data[0]); //Get DD
        var minutes = Number(data[1]); //Get MM.mmmmmmm
        convertedCoordinate = decimal + (minutes / 60.0);
        if (negativeSign == true) {
            convertedCoordinate *= -1.0;
        }
    }
    else if (dashCount == 2) //DD-MM-SS.ssss
    {
        coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH;

        var data = userEntry.split('-');
        var decimal = Number(data[0]); //Get DD
        var minutes = Number(data[1]); //Get MM

        //Find '.'
        if (userEntry.indexOf('.') == -1)
            coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH_NO_DECIMAL;

        var seconds = Number(data[2]); //Get SS.ssssss
        convertedCoordinate = decimal + (minutes / 60.0) + (seconds / 3600.0);
        if (negativeSign == true) {
            convertedCoordinate *= -1.0;
        }
    }
    else if (spaceCount == 0) //DD.ddddddddd
    {
        coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD;
        convertedCoordinate = userEntry;
        if (negativeSign == true) {
            convertedCoordinate *= -1.0;
        }
    }
    else if (spaceCount == 1) //DD MM.mmmmmmm
    {
        coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM;

        var data = userEntry.split(' ');
        var decimal = Number(data[0]); //Get DD
        var minutes = Number(data[1]); //Get MM.mmmmmmm
        convertedCoordinate = decimal + (minutes / 60.0);
        if (negativeSign == true) {
            convertedCoordinate *= -1.0;
        }
    }
    else if (spaceCount == 2) //DD MM SS.ssssss
    {
        coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS;

        var data = userEntry.split(' ');
        var decimal = Number(data[0]); //Get DD
        var minutes = Number(data[1]); //Get MM

        //Find '.'
        if (userEntry.indexOf('.') == -1)
            coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_NO_DECIMAL;

        var seconds = Number(data[2]); //Get SS.ssssss
        convertedCoordinate = decimal + (minutes / 60.0) + (seconds / 3600.0);
        if (negativeSign == true) {
            convertedCoordinate *= -1.0;
        }
    }

    //Minutes and seconds must be 0 to < 60. Otherwise a typo (ie, 40 75.0) becomes a plausible but wrong coordinate.
    //Matches the firmware's coordinateIdentifyInputType(). minutes and seconds are undefined for DD.ddddddddd.
    if (((typeof minutes !== 'undefined') && (isNaN(minutes) || (minutes < 0) || (minutes >= 60))) ||
        ((typeof seconds !== 'undefined') && (isNaN(seconds) || (seconds < 0) || (seconds >= 60)))) {
        convertedCoordinate = 0.0;
        return (CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN);
    }

    //Symbols are only valid in the space separated forms
    if (symbolFound) {
        if (coordinateInputType == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM)
            coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SYMBOL;
        else if ((coordinateInputType == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS)
            || (coordinateInputType == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_NO_DECIMAL))
            coordinateInputType = CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_SYMBOL;
        else {
            convertedCoordinate = 0.0;
            return (CoordinateTypes.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN);
        }
    }

    //console.log("convertedCoordinate: " + convertedCoordinate.toFixed(9));
    return (coordinateInputType);
}

//Given a coordinate and input type, output a string
//So DD.ddddddddd can become 'DD MM SS.ssssss', etc
function convertInput(coordinate, coordinateInputType) {
    coordinate = Number(coordinate);
    var t = Number(coordinateInputType);

    if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD)
        return (coordinate.toFixed(9));

    //Split the magnitude and put the sign in front. Taking the sign from the degrees loses it for
    //coordinates between -1 and 0 (ie, longitudes near the prime meridian).
    var sign = (coordinate < 0) ? "-" : "";
    var magnitude = Math.abs(coordinate);
    var pad = function (value, width) { return String(value).padStart(width, '0'); };

    //Round to the printed resolution before splitting into degrees, minutes and seconds. Otherwise
    //59.9999999999 seconds prints as 60.000000, which is not a valid entry.
    if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDMM
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDDMM
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_DASH
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SYMBOL) {
        var unitsPerMinute = 1e7; //7 decimal places of minutes
        var units = Math.round(magnitude * 60 * unitsPerMinute);
        var degrees = Math.floor(units / (60 * unitsPerMinute));
        var minutes = pad(((units - degrees * 60 * unitsPerMinute) / unitsPerMinute).toFixed(7), 10);

        if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDMM)
            return (sign + pad(degrees, 2) + minutes);
        if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDDMM)
            return (sign + pad(degrees, 3) + minutes);
        if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_DASH)
            return (sign + pad(degrees, 2) + "-" + minutes);
        if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SYMBOL)
            return (sign + pad(degrees, 2) + "°" + minutes + "'");
        return (sign + pad(degrees, 2) + " " + minutes);
    }

    if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_SYMBOL
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS_NO_DECIMAL
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_NO_DECIMAL
        || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH_NO_DECIMAL) {
        var noDecimal = (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS_NO_DECIMAL
            || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_NO_DECIMAL
            || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH_NO_DECIMAL);
        var unitsPerSecond = noDecimal ? 1 : 1e6; //Whole seconds or 6 decimal places
        var units = Math.round(magnitude * 3600 * unitsPerSecond);
        var degrees = Math.floor(units / (3600 * unitsPerSecond));
        units -= degrees * 3600 * unitsPerSecond;
        var minutes = Math.floor(units / (60 * unitsPerSecond));
        var seconds = (units - minutes * 60 * unitsPerSecond) / unitsPerSecond;
        seconds = noDecimal ? pad(seconds, 2) : pad(seconds.toFixed(6), 9);
        var dd = sign + pad(degrees, 2);
        var mm = pad(minutes, 2);

        if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS_NO_DECIMAL)
            return (dd + mm + seconds);
        if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH || t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH_NO_DECIMAL)
            return (dd + "-" + mm + "-" + seconds);
        if (t == CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_SYMBOL)
            return (dd + "°" + mm + "'" + seconds + "\"");
        return (dd + " " + mm + " " + seconds);
    }

    //Unknown type: show DD.ddddddddd rather than an empty box
    return (coordinate.toFixed(9));
}

function isdigit(c) { return /\d/.test(c); }

function setCharAt(str, index, chr) {
    if (index > str.length - 1) return str;
    return str.substring(0, index) + chr + str.substring(index + 1);
}

//Given an input type, return a printable string
function printableInputType(coordinateInputType) {
    switch (coordinateInputType) {
        default:
            return ("Unknown");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD):
            return ("DD.ddddddddd");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DDMM):
            return ("DDMM.mmmmmmm");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DDDMM):
            return ("DDDMM.mmmmmmm");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM):
            return ("DD MM.mmmmmmm");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_DASH):
            return ("DD-MM.mmmmmmm");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SYMBOL):
            return ("DD°MM.mmmmmmm'");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS):
            return ("DDMMSS.ssssss");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS):
            return ("DD MM SS.ssssss");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH):
            return ("DD-MM-SS.ssssss");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_SYMBOL):
            return ("DD°MM'SS.ssssss\"");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DDMMSS_NO_DECIMAL):
            return ("DDMMSS");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_NO_DECIMAL):
            return ("DD MM SS");
        case (CoordinateTypes.COORDINATE_INPUT_TYPE_DD_MM_SS_DASH_NO_DECIMAL):
            return ("DD-MM-SS");
    }
}

//Given a number as string, return the step based on the number of decimal places
function getDecimalPlacesStep(theVal) {
    var theStep = "";
    var decimalPlaces = 0;
    if (theVal.includes(".")) {
        var intDec = theVal.split('.');
        decimalPlaces = intDec[1].length;
    }

    if (decimalPlaces > 0) {
        theStep = " step='0.";
        for (let i = 1; i < decimalPlaces; i++) {
            theStep += "0";
        }
        theStep += "1'";
    }

    return (theStep);
}

function invalidateMessageRateMenus() {
    obtainedMessageList = false;
    obtainedMessageListBase = false;
    lastMessageType = "";
    lastMessageTypeBase = "";
    messageText = "";
    savedMessageNames.length = 0;
    savedMessageValues.length = 0;
    savedCheckboxNames.length = 0;
    savedCheckboxValues.length = 0;
    ge("messageList").innerHTML = "";
    ge("messageListBase").innerHTML = "";
}