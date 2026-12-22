/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
Tilt.ino

  Once RTK Fix is achieved, and the tilt sensor is activated (ie rocked back and forth) the tilt sensor
  generates binary-encoded lat/lon/alt values that are tilt-compensated. To get these values to the
  GIS Data Collector software, we need to transmit corrected NMEA sentences over Bluetooth. The
  Data Collector does not know anything is being tilt-compensated. To do this we must intercept
  NMEA from the UM980 and splice in the values from the tilt sensor. See tiltApplyCompensationGGA()
  as an example.

  The tilt sensor reports + and - numbers for Latitude/Longitude. Whereas NMEA expects positive
  numbers with letters N/S and E/W. Since we are splicing into NMEA, the correct N/S and E/W letters
  are already set. We just need to be sure the tilt-compensated values are positive using abs().
  This could lead to problems if the unit is within ~1m of the Equator and Prime Meridian but
  we don't consider those edges cases here.

  It looks like the IM19 only supports 115200 baud...

  On Torch:
    The IM19 UART2 is fed by the UM980 UART2
    The IM19 gets BESTPOSB, PSRVELB, GPGGA at 5Hz at 115200 baud
    The IM19 outputs the binary NAVI message on UART1. This is connected to ESP32 UART2 (SerialForTilt)
    tiltSensor->update() checks ESP32 UART2 for the most recent incoming binary data

  On Facet FP:
    LG290P with Tilt:
      The IM19 UART2 is fed by the LG290P UART3
      The IM19 gets GGA, RMC and GST at >= 5Hz at 115200 baud. Messages are enabled by setMessagesNMEA()
    mosaic-X5 with Tilt:
      The IM19 UART2 is fed by the X5 UART4
      mosaic-X5 setTilt() creates a Stream and outputs GGA, RMC and GST at 5Hz at 115200 baud
    ZED-X20P with Tilt:
      The IM19 UART2 is fed by the X20P UART1 - which also feeds ESP32 UART1
      The message rates and baud rate need to be configured according to what the IM19 needs

=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_IM19_IMU

IM19 * tiltSensor;

uint32_t tiltCrc;
float previousGGAUndulation = -9999.9999;

// Tilt-compensated position shared with the GNSS read task.
// tiltUpdate() runs in loop() and owns tiltSensor: it parses new IM19 data, and tiltStop() deletes the object.
// nmeaApplyCompensation() runs in gnssReadTask. If that task called tiltSensor directly it could read the
// object after loop() had deleted it (tilt exited by a button press), or while update() was rewriting it.
// Instead, loop() copies the position here and the GNSS task only reads this copy, both under tiltPositionLock.
struct TiltPosition
{
    bool valid; // True only while tilt is correcting
    bool bridging; // GNSS has no position: the IM19 position bridges the outage, reported as GGA fix quality 6
    double latitude;
    double longitude;
    double altitude; // Height above ellipsoid
    bool headingValid; // The IM19 filter is initialized, so its yaw is valid
    float heading;     // True heading in degrees, 0 to 360
};
static TiltPosition tiltPosition = {false, false, 0, 0, 0, false, 0};
static unsigned long tiltLastAcceptedMs; // Last time a tilt-compensated position was output with an accepted fix
static portMUX_TYPE tiltPositionLock = portMUX_INITIALIZER_UNLOCKED;

// Raw MEMS output (accelerometer, gyro, magnetometer) from the IM19, enabled by imuRawPrintRate
static bool tiltMemsOutputOn = false; // MEMS_OUTPUT has been turned on
static void tiltMemsOutputSet(bool enable);
static float tiltMagHeading;  // Degrees from magnetic north, 0 to 360, from tiltMagUpdate()
static bool tiltMagHeadingValid;
static unsigned long tiltRawPrintMs;

// Base motion guard: a tilt-equipped base stops sending corrections if it is moved while surveying or transmitting.
// Its corrections would otherwise shift every rover that uses them.
static volatile bool tiltBaseMoved = false; // Read by the GNSS read task
static bool tiltBaseReferenceSet;
static float tiltBaseReference[3]; // Gravity direction in the IM19 frame when the guard was armed
static unsigned long tiltBaseGuardStartMs;
static unsigned long tiltBaseExceededMs;

// Copy the latest IM19 position for use by the GNSS read task. Call only from the task that owns tiltSensor.
// bridging is true when GNSS has no position and the IM19 position stands in for it.
static void tiltPositionUpdate(bool bridging)
{
    if (tiltSensor == nullptr)
        return;

    // Read the sensor outside the lock so the critical section stays short
    double latitude = tiltSensor->getNaviLatitude();
    double longitude = tiltSensor->getNaviLongitude();
    double altitude = tiltSensor->getNaviAltitude();

    portENTER_CRITICAL(&tiltPositionLock);
    tiltPosition.latitude = latitude;
    tiltPosition.longitude = longitude;
    tiltPosition.altitude = altitude;
    tiltPosition.bridging = bridging;
    tiltPosition.valid = true;
    portEXIT_CRITICAL(&tiltPositionLock);
}

// On the Facet FP the IM19's forward axis (set by INSTALL_ANGLE) points out the back of the unit. Heading,
// roll and pitch are reported for the display side instead: the heading turns 180 degrees and roll and pitch
// change sign.
static bool tiltForwardIsReversed()
{
    return (variantHousingProperties->housing == RTK_HOUSING_FP);
}

// Convert an IM19 heading (radians) to degrees, 0 to 360, for the device's forward side
static float tiltHeadingToDevice(double headingRadians)
{
    float heading = headingRadians * 180.0 / PI;
    if (tiltForwardIsReversed())
        heading += 180.0;
    while (heading < 0)
        heading += 360.0;
    while (heading >= 360.0)
        heading -= 360.0;
    return (heading);
}

// Copy the IM19 heading for the GNSS read task (HDT output). Call only from the task that owns tiltSensor.
static void tiltHeadingUpdate()
{
    bool headingValid = false;
    float heading = 0;
    if ((online.imu_im19 == true) && (tiltSensor != nullptr) && (tiltSensor->getNaviAge() < 1000) &&
        tiltSensor->isHeadingValid())
    {
        heading = tiltHeadingToDevice(tiltSensor->getNaviHeading());
        headingValid = true;
    }

    portENTER_CRITICAL(&tiltPositionLock);
    tiltPosition.headingValid = headingValid;
    tiltPosition.heading = heading;
    portEXIT_CRITICAL(&tiltPositionLock);
}

// Get the heading for HDT. Returns false if it is not valid.
static bool tiltHeadingGet(float *heading)
{
    portENTER_CRITICAL(&tiltPositionLock);
    bool headingValid = tiltPosition.headingValid;
    *heading = tiltPosition.heading;
    portEXIT_CRITICAL(&tiltPositionLock);
    return (headingValid);
}

// Return true while the IM19 position is bridging a GNSS outage
static bool tiltIsBridging()
{
    portENTER_CRITICAL(&tiltPositionLock);
    bool bridging = tiltPosition.valid && tiltPosition.bridging;
    portEXIT_CRITICAL(&tiltPositionLock);
    return (bridging);
}

// Stop the GNSS read task from applying tilt compensation
static void tiltPositionInvalidate()
{
    portENTER_CRITICAL(&tiltPositionLock);
    tiltPosition.valid = false;
    tiltPosition.bridging = false;
    portEXIT_CRITICAL(&tiltPositionLock);
}

// Get a consistent copy of the tilt-compensated position. Returns false if tilt is not correcting.
// Takes plain doubles: Arduino generates prototypes ahead of the TiltPosition declaration.
static bool tiltPositionGet(double *latitude, double *longitude, double *altitude)
{
    portENTER_CRITICAL(&tiltPositionLock);
    TiltPosition position = tiltPosition;
    portEXIT_CRITICAL(&tiltPositionLock);

    *latitude = position.latitude;
    *longitude = position.longitude;
    *altitude = position.altitude;
    return position.valid;
}

// Attitude shared with the GNSS read task ($PSPNATT). loop() copies it after each update(), as it does
// the position above.
struct TiltAttitude
{
    bool valid;        // Roll and pitch are current
    bool headingValid; // The IM19 filter is initialized and the heading is current
    float roll;        // Degrees
    float pitch;       // Degrees
    float heading;     // Degrees, 0 to 360
    uint32_t copiedMs; // millis() of the copy
    bool magHeadingValid; // The magnetic heading is current
    float magHeading;     // Degrees from magnetic north, 0 to 360
};
static TiltAttitude tiltAttitude = {false, false, 0, 0, 0, 0, false, 0};

// Copy the latest IM19 attitude for use by the GNSS read task. Call only from the task that owns tiltSensor.
static void tiltAttitudeUpdate()
{
    TiltAttitude attitude = {false, false, 0, 0, 0, (uint32_t)millis(), false, 0};

    if ((online.imu_im19 == true) && (tiltSensor != nullptr) && (tiltSensor->getNaviAge() < 1000))
    {
        attitude.roll = tiltSensor->getNaviRollAngle() * RAD_TO_DEG;
        attitude.pitch = tiltSensor->getNaviPitchAngle() * RAD_TO_DEG;
        if (tiltForwardIsReversed())
        {
            attitude.roll = -attitude.roll;
            attitude.pitch = -attitude.pitch;
        }
        attitude.valid = true;

        // Roll and pitch are output from power on. The heading is estimated only once the filter is initialized,
        // which needs RTK Fix.
        if (tiltSensor->isHeadingValid())
        {
            attitude.heading = tiltHeadingToDevice(tiltSensor->getNaviHeading());
            attitude.headingValid = true;
        }

        attitude.magHeadingValid = tiltMagHeadingValid;
        attitude.magHeading = tiltMagHeading;
    }

    portENTER_CRITICAL(&tiltPositionLock);
    tiltAttitude = attitude;
    portEXIT_CRITICAL(&tiltPositionLock);
}

// Stop the GNSS read task from reporting the attitude
static void tiltAttitudeInvalidate()
{
    portENTER_CRITICAL(&tiltPositionLock);
    tiltAttitude.valid = false;
    tiltAttitude.headingValid = false;
    tiltAttitude.magHeadingValid = false;
    portEXIT_CRITICAL(&tiltPositionLock);
}

// Get a consistent copy of the attitude, in degrees. Returns false if roll and pitch are not current.
// *headingValid is false until the IM19 filter is initialized.
bool tiltAttitudeGet(float *roll, float *pitch, float *heading, bool *headingValid)
{
    portENTER_CRITICAL(&tiltPositionLock);
    TiltAttitude attitude = tiltAttitude;
    portEXIT_CRITICAL(&tiltPositionLock);

    // loop() may stop copying (menus, IM19 stopped): don't report an old attitude
    if ((millis() - attitude.copiedMs) > 2000)
        attitude.valid = false;

    *roll = attitude.roll;
    *pitch = attitude.pitch;
    *heading = attitude.heading;
    *headingValid = attitude.valid && attitude.headingValid;
    return attitude.valid;
}

// Magnetic heading for $PSPNATT, from the raw MEMS magnetometer. It is reported whether or not the compass has
// been calibrated; the device's own magnetic field makes an uncalibrated heading less accurate.
//
// The IM19 axes are forward, right, down and its accelerometer reports specific force: level and still it reads
// 0, 0, -1g. The device frame is forward (the display side on the Facet FP), right, down. The Facet FP mounts the
// IM19 upside down, so its right and down axes are reversed.
// The hard iron offsets and axis scales come from tiltMagCalibrate() and are applied in the sensor frame.
static float tiltMagBody[3];  // Smoothed, calibrated magnetic field, device frame, uT
static float tiltAccBody[3];  // Smoothed specific force, device frame, g
static double tiltMagLastTimestamp;
static uint32_t tiltMagUpdateMs;    // millis() of the last MEMS sample used
static bool tiltMagFilterStarted;

// The raw MEMS output is needed for the magnetic heading
static bool tiltMagWanted()
{
    return (settings.systemMessageRate_PSPNATT > 0);
}

// Convert a sensor frame vector to the device frame
static void tiltSensorToDevice(float *vector)
{
    if (variantHousingProperties->housing == RTK_HOUSING_FP)
    {
        vector[1] = -vector[1];
        vector[2] = -vector[2];
    }
}

// Compute the tilt-compensated magnetic heading (degrees, 0 to 360) of the device's forward axis.
// Returns false when the device is too close to vertical for a heading.
static bool tiltMagComputeHeading(const float *acc, const float *mag, float *heading)
{
    float roll = atan2f(-acc[1], -acc[2]);
    float pitch = atan2f(acc[0], sqrtf(acc[1] * acc[1] + acc[2] * acc[2]));
    if (fabsf(pitch) > (80.0 * DEG_TO_RAD))
        return (false);

    // Rotate the field into the local level plane
    float xh = mag[0] * cosf(pitch) + mag[1] * sinf(roll) * sinf(pitch) + mag[2] * cosf(roll) * sinf(pitch);
    float yh = mag[1] * cosf(roll) - mag[2] * sinf(roll);

    float degrees = atan2f(-yh, xh) * RAD_TO_DEG;
    if (degrees < 0)
        degrees += 360.0;
    if (degrees >= 360.0)
        degrees -= 360.0;
    *heading = degrees;
    return (true);
}

// Follow the raw MEMS readings and update the magnetic heading. Call only from the task that owns tiltSensor.
static void tiltMagUpdate()
{
    IM19_MEMS_data_t mems;
    if (tiltMagWanted() && tiltMemsOutputOn && tiltSensor->getMems(mems) && (tiltSensor->getMemsAge() < 500) &&
        (mems.timestamp != tiltMagLastTimestamp))
    {
        tiltMagLastTimestamp = mems.timestamp;
        tiltMagUpdateMs = millis();

        float acc[3] = {mems.accelX, mems.accelY, mems.accelZ};
        float mag[3] = {(mems.magX - settings.tiltMagOffsetX) * settings.tiltMagScaleX,
                        (mems.magY - settings.tiltMagOffsetY) * settings.tiltMagScaleY,
                        (mems.magZ - settings.tiltMagOffsetZ) * settings.tiltMagScaleZ};
        tiltSensorToDevice(acc);
        tiltSensorToDevice(mag);

        // Smooth the vectors, not the heading, so the average doesn't break at north
        const float alpha = 0.1;
        for (int axis = 0; axis < 3; axis++)
        {
            if (tiltMagFilterStarted == false)
            {
                tiltAccBody[axis] = acc[axis];
                tiltMagBody[axis] = mag[axis];
            }
            else
            {
                tiltAccBody[axis] += alpha * (acc[axis] - tiltAccBody[axis]);
                tiltMagBody[axis] += alpha * (mag[axis] - tiltMagBody[axis]);
            }
        }
        tiltMagFilterStarted = true;
    }

    // The heading goes stale when the MEMS output stops or $PSPNATT is turned off
    if ((tiltMagWanted() == false) || ((millis() - tiltMagUpdateMs) > 1000))
    {
        tiltMagFilterStarted = false;
        tiltMagHeadingValid = false;
        return;
    }

    float heading;
    tiltMagHeadingValid = tiltMagComputeHeading(tiltAccBody, tiltMagBody, &heading);
    if (tiltMagHeadingValid)
        tiltMagHeading = heading;
}

// Calibrate the compass: the user turns the device through every direction for 30 seconds while the extremes of
// each magnetometer axis are recorded. The middle of each axis range is the hard iron offset of the device.
void tiltMagCalibrate()
{
    if ((online.imu_im19 == false) || (tiltSensor == nullptr))
    {
        systemPrintln("The tilt sensor is not running. Enable Tilt Compensation, exit the menus, wait a few seconds and "
                      "try again.");
        return;
    }
    if (tiltCalIsActive())
    {
        systemPrintln("A tilt calibration session is running");
        return;
    }

    const uint32_t calibrationMs = 30 * 1000;
    systemPrintln();
    systemPrintln("Compass calibration: away from metal, slowly turn the device through every direction for 30 seconds:");
    systemPrintln("roll it all the way over, flip it end over end, and turn it face up and face down while turning it");
    systemPrintln("around. Press any key to stop early.");

    tiltMemsOutputSet(true);

    float minimum[3] = {1.0E6, 1.0E6, 1.0E6};
    float maximum[3] = {-1.0E6, -1.0E6, -1.0E6};
    uint32_t samples = 0;
    double lastTimestamp = 0;
    uint32_t startMs = millis();
    uint32_t printMs = startMs;

    clearBuffer();
    while ((millis() - startMs) < calibrationMs)
    {
        tiltCalParse(); // Check for the most recent incoming binary data

        IM19_MEMS_data_t mems;
        if (tiltSensor->getMems(mems) && (mems.timestamp != lastTimestamp))
        {
            lastTimestamp = mems.timestamp;
            float mag[3] = {mems.magX, mems.magY, mems.magZ};
            for (int axis = 0; axis < 3; axis++)
            {
                minimum[axis] = min(minimum[axis], mag[axis]);
                maximum[axis] = max(maximum[axis], mag[axis]);
            }
            samples++;
        }

        if ((millis() - printMs) >= 5000)
        {
            printMs = millis();
            systemPrintf("%d seconds left. Range (uT) X: %0.0f Y: %0.0f Z: %0.0f\r\n",
                         (int)((calibrationMs - (millis() - startMs)) / 1000), maximum[0] - minimum[0],
                         maximum[1] - minimum[1], maximum[2] - minimum[2]);
        }

        if (systemAvailable())
            break;
        delay(1);
    }
    clearBuffer();

    // A full turn sweeps each axis through twice the local field strength (25 to 65 uT on the Earth's surface)
    float radius[3];
    bool coverage = (samples > 100);
    for (int axis = 0; axis < 3; axis++)
    {
        radius[axis] = (maximum[axis] - minimum[axis]) / 2.0;
        if (radius[axis] < 20.0)
            coverage = false;
    }
    float averageRadius = (radius[0] + radius[1] + radius[2]) / 3.0;
    for (int axis = 0; axis < 3; axis++)
        if ((radius[axis] < (averageRadius / 1.5)) || (radius[axis] > (averageRadius * 1.5)))
            coverage = false;

    if (coverage == false)
    {
        systemPrintf("Compass calibration failed: not enough rotation (%d samples, range (uT) X: %0.0f Y: %0.0f Z: "
                     "%0.0f). The previous calibration is kept.\r\n",
                     (int)samples, radius[0] * 2, radius[1] * 2, radius[2] * 2);
        return;
    }

    settings.tiltMagOffsetX = (maximum[0] + minimum[0]) / 2.0;
    settings.tiltMagOffsetY = (maximum[1] + minimum[1]) / 2.0;
    settings.tiltMagOffsetZ = (maximum[2] + minimum[2]) / 2.0;
    settings.tiltMagScaleX = averageRadius / radius[0];
    settings.tiltMagScaleY = averageRadius / radius[1];
    settings.tiltMagScaleZ = averageRadius / radius[2];
    settings.tiltMagCalibrated = true;
    recordSystemSettings();
    tiltMagFilterStarted = false;

    systemPrintf("Compass calibrated: field strength %0.1f uT, offsets (uT) %0.1f %0.1f %0.1f, scales %0.3f %0.3f "
                 "%0.3f\r\n",
                 averageRadius, settings.tiltMagOffsetX, settings.tiltMagOffsetY, settings.tiltMagOffsetZ,
                 settings.tiltMagScaleX, settings.tiltMagScaleY, settings.tiltMagScaleZ);
}

// Get the magnetic heading in degrees from magnetic north. Returns false when there is no current heading
// ($PSPNATT off, no raw MEMS data, or the device is near vertical). *calibrated tells if the compass is calibrated.
bool tiltMagHeadingGet(float *heading, bool *calibrated)
{
    *calibrated = settings.tiltMagCalibrated;
    portENTER_CRITICAL(&tiltPositionLock);
    bool valid = tiltAttitude.magHeadingValid;
    *heading = tiltAttitude.magHeading;
    uint32_t copiedMs = tiltAttitude.copiedMs;
    portEXIT_CRITICAL(&tiltPositionLock);

    if ((millis() - copiedMs) > 2000)
        valid = false;
    return (valid);
}

// Tilt compensation sensor state machine
void tiltUpdate()
{
    // With tilt compensation off, $PSPNATT keeps the IM19 running for its attitude (roll and pitch)
    // A tilt calibration session also needs it
    bool tiltWanted = settings.enableTiltCompensation || (settings.systemMessageRate_PSPNATT > 0) || tiltCalIsActive();

    // If the user has disabled the device, shut it down
    if ((tiltWanted == false) && (tiltState != TILT_DISABLED))
    {
        tiltStop(); // Stop serial inteface. Mark IMU offline.
        tiltState = TILT_DISABLED;
    }

    // Tilt compensation turned off while the IM19 stays on for $PSPNATT: stop compensating
    if ((settings.enableTiltCompensation == false) &&
        ((tiltState == TILT_INITIALIZED) || (tiltState == TILT_CORRECTING)))
    {
        tiltPositionInvalidate();
        tiltState = TILT_STARTED;
    }

    tiltRawUpdate(); // Turn the raw MEMS output on or off, print the raw readings
    if ((online.imu_im19 == true) && (tiltSensor != nullptr))
        tiltMagUpdate(); // Magnetic heading for $PSPNATT
    tiltBaseGuardUpdate(); // Stop base corrections if the base is moved
    tiltHeadingUpdate(); // Publish the heading for HDT

    switch (tiltState)
    {
    default:
        systemPrintf("Unknown tiltState: %d\r\n", tiltState);
        break;

    case TILT_NOT_PRESENT:
        if (present.imu_im19 == true)
        {
            // Try multiple times to configure IM19
            uint8_t maxTries = 3;
            for (int x = 0; x < maxTries; x++)
            {
                beginTilt(); // Start serial interface, get version, configure IM19
                if (online.imu_im19 == true)
                    break;
            }

            if (online.imu_im19 == true)
                tiltState = TILT_STARTED;
            else
            {
                systemPrintln("Tilt sensor failed to configure after multiple attempts.");
                tiltFailedBegin = true;
                tiltState = TILT_DISABLED;

                // A sensor found once by autodetection (Facet FP) is otherwise assumed present at every boot,
                // and the product name keeps its -T. Run the autodetection again at the next boot instead.
                if (settings.detectedTilt == true)
                {
                    systemPrintln("Tilt autodetection will run again at the next boot");
                    settings.detectedTilt = false;
                    settings.testedTilt = false;
                    recordSystemSettings();
                }
            }
        }

        break;

    case TILT_DISABLED:
        if ((tiltWanted == true) && (tiltFailedBegin == false))
        {
            tiltState = TILT_NOT_PRESENT; // Begin the machine again
        }
        break;

    case TILT_STARTED:
        // Parse the incoming data even without RTK Fix. This keeps the UART buffer from overflowing, and keeps
        // the attitude and raw MEMS readings current.
        tiltCalParse(); // Check for the most recent incoming binary data
        tiltAttitudeUpdate(); // Publish the attitude for $PSPNATT

        // With tilt compensation off the IM19 only reports its attitude
        if (settings.enableTiltCompensation == false)
            break;

        // RTK Fix required for isInitialized so don't check tilt until we have RTK Fix.
        if (gnss->isRTKFix() == false)
            break;

        // Waiting for user to rock unit back and forth

        // Check IMU state at 1Hz
        if (millis() - lastTiltCheck > 1000)
        {
            lastTiltCheck = millis();

            if ((settings.antennaHeight_mm < 500) && (!inMainMenu))
                systemPrintf("Warning: Short pole length detected: %0.3fm\r\n", settings.antennaHeight_mm / 1000.0);

            if (settings.enableImuDebug == true)
                printTiltDebug();

            // Check to see if tilt compensation is active
            if (tiltSensor->isCorrecting())
            {
                beepPlay(BEEP_TILT_CORRECTING); // Audibly indicate the start of tilt

                lastTiltBeepMs = millis();

                tiltPositionUpdate(false); // Have a position ready before NMEA compensation begins
                tiltLastAcceptedMs = millis();
                tiltState = TILT_CORRECTING;
            }

            // Check to see if tilt sensor is ready to be rocked
            else if (tiltSensor->isInitialized())
            {
                beepPlay(BEEP_TILT_INITIALIZED); // Audibly ask the user to rock the pole

                lastTiltBeepMs = millis();

                tiltState = TILT_INITIALIZED;
            }
        }
        break;

    case TILT_INITIALIZED:
        // Waiting for user to rock unit back and forth
        tiltCalParse(); // Check for the most recent incoming binary data
        tiltAttitudeUpdate(); // Publish the attitude for $PSPNATT

        // Check IMU state at 1Hz
        if ((millis() - lastTiltCheck) > 1000)
        {
            lastTiltCheck = millis();

            if ((settings.antennaHeight_mm < 500) && (!inMainMenu))
                systemPrintf("Warning: Short pole length detected: %0.3fm\r\n", settings.antennaHeight_mm / 1000.0);

            if (settings.enableImuDebug == true)
                printTiltDebug();

            // Check to see if tilt compensation is active
            if (tiltSensor->isCorrecting())
            {
                beepPlay(BEEP_TILT_CORRECTING); // Audibly indicate the start of tilt

                lastTiltBeepMs = millis();

                tiltPositionUpdate(false); // Have a position ready before NMEA compensation begins
                tiltLastAcceptedMs = millis();
                tiltState = TILT_CORRECTING;
            }
        }
        break;

    case TILT_CORRECTING:
        tiltCalParse(); // Check for the most recent incoming binary data
        tiltAttitudeUpdate(); // Publish the attitude for $PSPNATT

        // Compensate positions only while the GNSS fix is one the user accepts (tiltMinimumFix). Below that,
        // GNSS positions pass through unchanged, and compensation resumes when the fix returns. No beep: the
        // fix type is reported in GGA for the GIS app to record with each point.
        // When GNSS loses its position entirely, the IM19 position bridges the outage for up to
        // tiltBridgeSeconds, reported as GGA fix quality 6 (estimated).
        if (tiltFixAccepted())
        {
            tiltPositionUpdate(false); // Publish the latest position to the GNSS read task
            tiltLastAcceptedMs = millis();
        }
        else if (tiltBridgeAllowed())
            tiltPositionUpdate(true);
        else
            tiltPositionInvalidate();

        // Check IMU state at 1Hz
        if ((millis() - lastTiltCheck) > 1000)
        {
            lastTiltCheck = millis();

            if (settings.enableImuDebug == true)
                printTiltDebug();

            // The IM19 stays initialized when the fix drops from RTK Fix to RTK Float, PPP or 3D. Leave only
            // when it stops correcting, for example after a filter reset, and needs to be initialized again.
            if (tiltSensor->isCorrectingAnyFix() == false)
            {
                tiltPositionInvalidate();
                tiltState = TILT_STARTED;

                // Beep to indicate tilt compensation was lost
                beepPlay(BEEP_TILT_STOPPED);
            }
        }

        // While positions are being compensated, play a short beep every 10 seconds. Not during a tilt
        // calibration session: its own sounds guide the user.
        if (tiltIsCompensating() && (tiltCalIsActive() == false) && ((millis() - lastTiltBeepMs) > 10000))
        {
            lastTiltBeepMs = millis();
            beepPlay(BEEP_TILT_HEARTBEAT);
        }

        break;

    case TILT_REQUEST_STOP:
        tiltStop(); // Stop serial inteface. Mark IMU offline.
        tiltState = TILT_DISABLED;
        break;
    }

    tiltCalUpdate(); // Tilt geometry calibration session
}

/*Datasheet initialization steps:
    Step one: Rotate the receiver in hand, or shake it.

    Step two: If the heading angle becomes 0-180 degrees (or 0-(-180) degrees) it
    means step two has been entered. Wait for RTK to output the fixed solution.

    Step three: Some rocking is required to make accuracy meet the requirements. Rock rod back and
    forth for 5-6 seconds. Maintain the same speed when shaking. 1-2m/s is enough. Rotate the rod 90
    degrees and continue to rock until the init is complete. The status word becomes ready.
*/
void printTiltDebug()
{
    if (inMainMenu)
        return;

    uint32_t naviStatus = tiltSensor->getNaviStatus();
    // systemPrintf("NAVI timestamp: %0.0f lat: %0.4f lon: %0.4f alt: %0.2f\r\n", tiltSensor->getNaviTimestamp(),
    //              tiltSensor->getNaviLatitude(), tiltSensor->getNaviLongitude(), tiltSensor->getNaviAltitude());

    systemPrint("Tilt ");

    if (tiltState == TILT_STARTED)
        systemPrint("STARTED");
    else if (tiltState == TILT_INITIALIZED)
        systemPrint("INITIALIZED");
    else if (tiltState == TILT_CORRECTING)
        systemPrint("CORRECTING");

    systemPrintf(" Status: 0x%04X Pole angle: %0.1f - ", naviStatus, tiltGetPoleAngle());

    // 0 = No fix, 1 = 3D, 4 = RTK Fix
    int solutionState = tiltSensor->getGnssSolutionState();
    if (solutionState == 4)
        systemPrint("RTK Fix");
    else if (solutionState == 3)
        systemPrint("RTK Float");
    else if (solutionState == 2)
        systemPrint("DGPS Fix");
    else if (solutionState == 1)
        systemPrint("3D Fix");
    else if (solutionState == 0)
        systemPrint("No Fix");
    else
        systemPrintf("solutionState %d", tiltSensor->getGnssSolutionState());

    systemPrintln();

    // if (naviStatus & (1 << 0))
    //     systemPrintln("Status: Filter uninitialized"); // Finit 0x1
    if (naviStatus & (1 << 1))
        systemPrintln("Status: Filter convergence complete"); // Ready 0x2
    if (naviStatus & (1 << 2))
        systemPrintln("Status: In filter convergence"); // Inaccurate 0x4
    if (naviStatus & (1 << 3))
        systemPrintln("Status: Excessive tilt angle"); // TiltReject 0x8

    if (naviStatus & (1 << 4))
        systemPrintln("Status: GNSS Positioning data difference"); // GnssReject 0x10
    if (naviStatus & (1 << 5))
        systemPrintln("Status: Filter Reset"); // FReset 0x20
    if (naviStatus & (1 << 6))
        systemPrintln("Status: Tilt estimation Phase 1"); // FixRlsStage1 0x40
    if (naviStatus & (1 << 7))
        systemPrintln("Status: Tilt estimation Phase 2"); // FixRlsStage2 0x80

    if (naviStatus & (1 << 8))
        systemPrintln("Status: Tilt estimation Phase 3"); // FixRlsStage3 0x100
    if (naviStatus & (1 << 9))
        systemPrintln("Status: Tilt estimation Phase 4"); // FixRlsStage4 0x200
    if (naviStatus & (1 << 10))
        systemPrintln("Status: Tilt estimation Complete"); // FixRlsOK 0x400

    if (naviStatus & (1 << 13))
        systemPrintln("Status: Initialize shaking direction 1"); // Direction1 0x2000
    if (naviStatus & (1 << 14))
        systemPrintln("Status: Initialize shaking direction 2"); // Direction2 0x4000

    if (naviStatus & (1 << 16))
        systemPrintln("Status: Filter determines GNSS data is invalid"); // GnssLost 0x10000
    if (naviStatus & (1 << 17))
        systemPrintln("Status: Initialization complete"); // FInitOk 0x20000
    // if (naviStatus & (1 << 18))
    //     systemPrintln("Status: PPS signal received"); // PPSReady 0x40000
    // if (naviStatus & (1 << 19))
    //     systemPrintln("Status: Module time synchronization successful"); // SyncReady 0x80000
    // if (naviStatus & (1 << 20)) //0x100000
    //     systemPrintln("Status: GNSS Connected"); //Module parses to RTK data "); // GnssConnect
    //     0x100000
    // if (naviStatus > 0x1FFFFF)
    // {
    //     uint32_t bitsToShow = 0xFFFFFFFF ^ 0x1FFFFF; // Clear all lower/known bits
    //     systemPrintf("Unknown tilt status bits set: 0x%04X\r\n", naviStatus & bitsToShow);
    // }
}

// Start communication with the IM19 IMU
void beginTilt()
{
    // Use UART2 on the ESP32 to receive IMU corrections
    // Shown as UART2 on these schematics: Torch, Facet FP
    beginUart2Serial();
    if (SerialForTilt == nullptr)
        return;

    tiltSensor = new IM19();
    if (settings.enableImuDebug == true)
        tiltSensor->enableDebugging(); // Print all debug to Serial

    if (tiltSensor->begin(*SerialForTilt) == false) // Give the serial port over to the library
    {
        tiltStop(); // Stop serial inteface. Mark IMU offline.
        return;
    }

    bool result = true;

    result &= tiltSensor->getAppVersion(imuFirmwareVersionInt);

    char rawFirmwareVersionStr[32]; // Ex: IM19_H2_B2.2_A11.4.1
    result &= tiltSensor->getVersion(rawFirmwareVersionStr, sizeof(rawFirmwareVersionStr));

    // Pull the pure number app version out of the full version string Ex: IM19_H2_B2.2_A11.4.1 -> 11.4.1
    char *appVersionPtr = strstr(rawFirmwareVersionStr, "A");
    if (appVersionPtr != nullptr)
    {
        snprintf(imuFirmwareVersionStr, sizeof(imuFirmwareVersionStr), "%s", appVersionPtr + 1);
    }
    else
    {
        systemPrintln("IM19 App Version not found in full version string");
        imuFirmwareVersionStr[0] = '\0';
    }

    if (settings.enableImuDebug == true)
        systemPrintf("IM19 Full Version: %s\r\n", rawFirmwareVersionStr);
    else
        systemPrintf("IMU firmware: %s\r\n", imuFirmwareVersionStr);

    // The filter has a set of default parameters, which can be loaded when setting an error.
    result &= tiltSensor->sendCommand("LOAD_DEFAULT");

    // Use serial port 2 as the serial port for communication with GNSS
    result &= tiltSensor->sendCommand("GNSS_PORT=PHYSICAL_UART2");

    // Use serial port 1 as the main output with combined navigation data output
    result &= tiltSensor->sendCommand("NAVI_OUTPUT=UART1,ON");

    // The following commands take time to output their full response. Delay to allow the serial to arrive, and then be
    // flushed by the next sendCommand().

    // If defined, set the IMU installation angle - before LEVER_ARM2
    // "the AT+INSTALL_ANGLE command must be sent firstly"
    if (strlen(variantHousingProperties->installAngle) > 0)
        result &= tiltSensor->sendCommand(variantHousingProperties->installAngle);

    delay(25);

    // Set the LEVER_ARM(2) distance of the antenna ARP from the IMU
    result &= tiltSensor->sendCommand(variantHousingProperties->leverArm);

    delay(25);

    // Set the overall length of the GNSS setup in meters: rod length 1800mm + internal length 96.45mm + antenna
    // POC 19.25mm = 1915.7mm
    char clubVector[strlen("CLUB_VECTOR=0,0,1.916") + 1];

    snprintf(clubVector, sizeof(clubVector), "CLUB_VECTOR=0,0,%0.3f",
             (settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);

    if (settings.enableImuCompensationDebug == true)
        systemPrintf("Setting club vector to: %s\r\n", clubVector);

    result &= tiltSensor->sendCommand(clubVector);

    delay(25);

    // Configure interface type
    result &= tiltSensor->sendCommand(variantHousingProperties->gnssCard);

    // Configure as tilt measurement mode
    result &= tiltSensor->sendCommand("WORK_MODE=408"); // From stock firmware

    // AT+HIGH_RATE=[ENABLE | DISABLE] - try to slow down NAVI
    result &= tiltSensor->sendCommand("HIGH_RATE=DISABLE");

    // Turn off MEMS output.
    // result &= tiltSensor->sendCommand("MEMS_OUTPUT=UART1,ON"); //Stock firmware enables MEMS
    result &= tiltSensor->sendCommand("MEMS_OUTPUT=UART1,OFF");
    tiltMemsOutputOn = false; // tiltRawUpdate() turns it on at run time, never saved

    // The 'CORRECT_HOLDER' command is not supported on app versions 11.1 and later.
    // The command *is* supported on older 6.1 and 9.2 firmware. The command is not documented in the IM19 datasheet,
    // but was found in the Torch v2 example firmware.
    if (imuFirmwareVersionInt <= 920)
    {
        result &=
            tiltSensor->sendCommand("CORRECT_HOLDER=ENABLE"); // Unknown new command found in Torch v2 example firmware
    }

    // Trigger IMU on PPS from GNSS
    result &= tiltSensor->sendCommand("SET_PPS_EDGE=RISING");

    // Enable magnetic field mode
    // 'it is recommended to use the magnetic field initialization mode to speed up the initialization process'
    result &= tiltSensor->sendCommand("AHRS=ENABLE");

    result &= tiltSensor->sendCommand("MAG_AUTO_SAVE=ENABLE");

    if (result == true)
    {
        if (tiltSensor->saveConfiguration() == true)
        {
            systemPrintln("Tilt sensor configuration complete");
            online.imu_im19 = true;
            return; // Success
        }
    }

    tiltStop(); // Stop serial inteface. Mark IMU offline.
}

// beginTilt() reads the IM19 firmware version only when tilt compensation starts. When it is off, read the
// version once, the first time it is needed, and keep it in imuFirmwareVersionStr. The version changes only
// with an IM19 firmware update, which is followed by a reboot. Must be called from the main loop: the Facet FP
// shares ESP32 UART2 between the IM19 and LoRa configuration, which also runs from the main loop and returns
// the switch to the IM19 when done.
void tiltReadVersionOnce()
{
    static bool versionReadAttempted = false;

    if (versionReadAttempted || (strlen(imuFirmwareVersionStr) > 0) || (present.imu_im19 == false))
        return;

    // A running tilt sensor owns the serial port, and beginTilt() has already read the version
    if (tiltSensor != nullptr)
        return;

    versionReadAttempted = true;

    if (beginUart2Serial() == false)
        return;

    // Connect ESP32 UART2 to the IM19
    if (productVariant == RTK_FACET_FP)
        gpioExpanderSelectImu();
    serialInputClear(SerialForTilt);

    IM19 *versionSensor = new IM19();
    if (versionSensor == nullptr)
        return;

    if (settings.enableImuDebug == true)
        versionSensor->enableDebugging(); // Print all debug to Serial

    if (versionSensor->begin(*SerialForTilt) == true)
    {
        char rawFirmwareVersionStr[32]; // Ex: IM19_H2_B2.2_A11.4.1
        if (versionSensor->getVersion(rawFirmwareVersionStr, sizeof(rawFirmwareVersionStr)) == true)
        {
            // Pull the pure number app version out of the full version string Ex: IM19_H2_B2.2_A11.4.1 -> 11.4.1
            char *appVersionPtr = strstr(rawFirmwareVersionStr, "A");
            if (appVersionPtr != nullptr)
                snprintf(imuFirmwareVersionStr, sizeof(imuFirmwareVersionStr), "%s", appVersionPtr + 1);
        }
    }
    else if (settings.enableImuDebug == true)
        systemPrintln("IM19 did not respond to the version request");

    delete versionSensor;
    serialInputClear(SerialForTilt);
}

// Based on the imuFirmwareVersionStr, modify major, minor, and patch to reflect the IM19 firmware version. Ex: 11.4.1 -> 11, 4, 1, 11.4 -> 11, 4, 0
// Gracefully handle missing patch version
bool tiltGetVersion(int &major, int &minor, int &patch, int &revision, int &releaseCandidate)
{
    major = 0;
    minor = 0;
    patch = 0;
    revision = 0;
    releaseCandidate = 0;

    tiltReadVersionOnce();

    if (strlen(imuFirmwareVersionStr) == 0)
        return false;

    char versionCopy[32];
    snprintf(versionCopy, sizeof(versionCopy), "%s", imuFirmwareVersionStr);

    char *token = strtok(versionCopy, ".");
    if (token != nullptr)
        major = atoi(token);

    token = strtok(nullptr, ".");
    if (token != nullptr)
        minor = atoi(token);

    token = strtok(nullptr, ".");
    if (token != nullptr)
        patch = atoi(token);
    return true;
}

// Turn the IM19 raw MEMS output (100Hz) on or off. Not saved: the IM19 boots with it off.
static void tiltMemsOutputSet(bool enable)
{
    // Record the request even if the IM19 does not answer, so a failure is not retried on every loop
    tiltMemsOutputOn = enable;

    // The binary stream can corrupt a command response, so try more than once
    for (int x = 0; x < 3; x++)
    {
        if (tiltSensor->setMems("UART1", enable ? "ON" : "OFF"))
        {
            if (settings.enableImuDebug == true)
                systemPrintf("IMU raw output %s\r\n", enable ? "on" : "off");
            return;
        }
    }
    systemPrintf("Failed to turn %s the IMU raw output\r\n", enable ? "on" : "off");
}

// Follow imuRawPrintRate: turn the raw MEMS output on or off, and print the raw readings at that rate
void tiltRawUpdate()
{
    if (online.imu_im19 == false || tiltSensor == nullptr)
        return;

    // A tilt calibration session records the raw output
    // and the magnetic heading needs the magnetometer
    bool rawWanted = (settings.imuRawPrintRate > 0) || tiltCalIsActive() || tiltMagWanted();
    if (rawWanted != tiltMemsOutputOn)
        tiltMemsOutputSet(rawWanted);

    if (settings.imuRawPrintRate == 0)
        return;

    // Print at most 10 times a second: more would overrun the console
    float intervalSec = settings.imuRawPrintRate;
    if (intervalSec < 0.1)
        intervalSec = 0.1;
    if ((millis() - tiltRawPrintMs) < (unsigned long)(intervalSec * 1000))
        return;
    tiltRawPrintMs = millis();

    if (inMainMenu)
        return;

    IM19_MEMS_data_t mems;
    if (tiltSensor->getMems(mems) == false)
    {
        systemPrintln("IMU raw: no MEMS data received");
        return;
    }

    // MEMS: accelerometer in g, gyro in rad/s (printed in deg/s), magnetometer in uT
    // NAVI: attitude in radians (printed in degrees)
    const float radToDeg = 180.0 / PI;
    systemPrintf("IMU raw %09.2f acc(g) %7.4f %7.4f %7.4f gyro(dps) %8.3f %8.3f %8.3f mag(uT) %7.2f %7.2f %7.2f "
                 "age %lums | roll %7.2f pitch %7.2f yaw %7.2f status 0x%06X\r\n",
                 mems.timestamp, mems.accelX, mems.accelY, mems.accelZ, mems.gyroX * radToDeg,
                 mems.gyroY * radToDeg, mems.gyroZ * radToDeg, mems.magX, mems.magY, mems.magZ,
                 (unsigned long)tiltSensor->getMemsAge(), tiltSensor->getNaviRollAngle() * radToDeg,
                 tiltSensor->getNaviPitchAngle() * radToDeg, tiltSensor->getNaviHeading() * radToDeg,
                 tiltSensor->getNaviStatus());
}

// Return true when the GNSS fix is good enough to output tilt-compensated positions (tiltMinimumFix)
static bool tiltFixAccepted()
{
    if (gnss->isRTKFix())
        return (true);
    if ((settings.tiltMinimumFix >= TILT_MINIMUM_FIX_FLOAT) && (gnss->isRTKFloat() || gnss->isPppConverged()))
        return (true);
    if ((settings.tiltMinimumFix >= TILT_MINIMUM_FIX_3D) && gnss->isFixed())
        return (true);
    return (false);
}

// Return true when the IM19 position may bridge a GNSS outage: GNSS has no position at all, a tilt-compensated
// position with an accepted fix was output within tiltBridgeSeconds, and the IM19 output is current.
// The IM19 error grows quickly without GNSS: about 10cm after 5 seconds, 4m after 30 seconds.
static bool tiltBridgeAllowed()
{
    if (settings.tiltBridgeSeconds == 0)
        return (false);
    if (gnss->isFixed())
        return (false); // GNSS has a position, possibly below tiltMinimumFix: report it instead
    if ((millis() - tiltLastAcceptedMs) >= (settings.tiltBridgeSeconds * 1000UL))
        return (false);
    return (tiltSensor->getNaviAge() < 500);
}

// Return true while positions are being tilt compensated
bool tiltIsCompensating()
{
    double latitude;
    double longitude;
    double altitude;
    return (tiltPositionGet(&latitude, &longitude, &altitude));
}

// Gravity direction in the IM19 frame from the NAVI roll and pitch (radians), as a unit vector.
// Roll and pitch are valid from power on, without a GNSS fix.
static void tiltGravityVector(float roll, float pitch, float *vector)
{
    vector[0] = -sin(pitch);
    vector[1] = sin(roll) * cos(pitch);
    vector[2] = cos(roll) * cos(pitch);
}

// Angle of the pole from vertical in degrees, or -1 if the attitude is not known.
// The IM19 Z axis runs along the pole. Some products mount the IM19 upside down, so either end of Z counts.
float tiltGetPoleAngle()
{
    if ((online.imu_im19 == false) || (tiltSensor == nullptr) || (tiltSensor->getNaviAge() > 2000))
        return (-1);

    float gravity[3];
    tiltGravityVector(tiltSensor->getNaviRollAngle(), tiltSensor->getNaviPitchAngle(), gravity);
    float cosAngle = fabs(gravity[2]);
    if (cosAngle > 1.0)
        cosAngle = 1.0;
    return (acos(cosAngle) * 180.0 / PI);
}

// Return true when the base has moved and its corrections are stopped
bool tiltBaseHasMoved()
{
    return (tiltBaseMoved);
}

// Watch the attitude of a base while it surveys in or transmits corrections. If it tilts by more than
// baseMotionThreshold degrees for 2 seconds, stop its corrections. Re-starting the base clears the stop.
void tiltBaseGuardUpdate()
{
    bool guarded = (systemState == STATE_BASE_TEMP_SURVEY_STARTED) || (systemState == STATE_BASE_TEMP_TRANSMITTING) ||
                   (systemState == STATE_BASE_FIXED_TRANSMITTING);

    bool enabled = settings.enableBaseMotionGuard && (settings.baseMotionThreshold > 0);

    if ((enabled == false) || (guarded == false) || (online.imu_im19 == false) || (tiltSensor == nullptr))
    {
        // Leaving the base states (mode change, new survey) or turning the guard off clears a stop
        if (tiltBaseMoved)
            systemPrintln("Base corrections resumed");
        tiltBaseMoved = false;
        tiltBaseReferenceSet = false;
        tiltBaseGuardStartMs = 0;
        return;
    }

    if (tiltBaseMoved)
        return; // Stay stopped until the base is re-started

    if (tiltSensor->getNaviAge() > 2000)
        return; // No attitude data

    float gravity[3];
    tiltGravityVector(tiltSensor->getNaviRollAngle(), tiltSensor->getNaviPitchAngle(), gravity);

    if (tiltBaseGuardStartMs == 0)
        tiltBaseGuardStartMs = millis();

    // Let the tripod settle after the user walks away, then record the reference attitude
    if (tiltBaseReferenceSet == false)
    {
        if ((millis() - tiltBaseGuardStartMs) < 10000)
            return;
        memcpy(tiltBaseReference, gravity, sizeof(gravity));
        tiltBaseReferenceSet = true;
        tiltBaseExceededMs = 0;
        if (settings.enableImuDebug == true)
            systemPrintln("Base motion guard armed");
        return;
    }

    float dot = (gravity[0] * tiltBaseReference[0]) + (gravity[1] * tiltBaseReference[1]) +
                (gravity[2] * tiltBaseReference[2]);
    if (dot > 1.0)
        dot = 1.0;
    float angle = acos(dot) * 180.0 / PI;

    if (angle < settings.baseMotionThreshold)
    {
        tiltBaseExceededMs = 0;
        return;
    }

    // Ignore a knock that settles back: the change must last 2 seconds
    if (tiltBaseExceededMs == 0)
    {
        tiltBaseExceededMs = millis();
        return;
    }
    if ((millis() - tiltBaseExceededMs) < 2000)
        return;

    tiltBaseMoved = true;
    systemPrintf("Base moved %0.2f degrees. Corrections stopped: re-start the base to resume.\r\n", angle);
}

// Stops serial inteface. Marks tilt offline.
void tiltStop()
{
    // The GNSS read task must stop using the tilt position before the sensor goes away
    tiltPositionInvalidate();
    tiltAttitudeInvalidate();

    // Free the resources
    if (tiltSensor != nullptr)
    {
        // A 100Hz binary stream breaks the command responses: stop it so the next beginTilt() can configure the IM19
        if (tiltMemsOutputOn)
            tiltMemsOutputSet(false);

        delete tiltSensor;
        tiltSensor = nullptr;
    }

    // Gracefully stop the UART before freeing resources
    while (SerialForTilt->available())
        SerialForTilt->read();

    // Beep to indicate we are going offline - but only from tiltRequestStop
    if (tiltState == TILT_REQUEST_STOP)
        beepPlay(BEEP_TILT_STOPPED);

    online.imu_im19 = false;
}

// Called by other tasks. Prevents stopping serial port while within a library transaction.
void tiltRequestStop()
{
    tiltState = TILT_REQUEST_STOP;
}

bool tiltIsCorrecting()
{
    if (tiltState == TILT_CORRECTING)
        return (true);

    return (false);
}

// Restore the tilt sensor to factory settings
void tiltSensorFactoryReset()
{
    if (tiltState >= TILT_STARTED)
        tiltSensor->factoryReset();
}

// Modify a GGA/GNS/GLL/RMC sentence with tilt compensation
// Auto-detects sentence type and will only modify sentences that have lat/lon/alt (ie GGA yes, GSV no)
// Which sentences have altitude? Yes: GGA, GNS No: RMC, GLL
// Which sentences have undulation? Yes: GGA, GNS No: RMC, GLL
// While the IM19 bridges a GNSS outage, a GGA without a position is rebuilt from the IM19 position, which
// changes its length: *sentenceLength is updated and bufferLength limits the new sentence.
void nmeaApplyCompensation(char *nmeaSentence, size_t *sentenceLengthPtr, size_t bufferLength)
{
    // If tilt is off, and outputTipAltitude is disabled, then pass GNSS data without modification
    if (tiltIsCorrecting() == false && settings.outputTipAltitude == false)
        return;

    int sentenceLength = *sentenceLengthPtr;
    if (sentenceLength < 7)
        return;

    // Identify sentence type
    char sentenceType[strlen("GGA") + 1] = {0};
    strncpy(sentenceType, &nmeaSentence[3],
            3); // Copy three letters, starting in spot 3. Null terminated from array initializer.

    // While bridging, GNSS has no position: only GGA is rebuilt, the other sentences pass unchanged
    if (tiltIsBridging())
    {
        if (strncmp(sentenceType, "GGA", sizeof(sentenceType)) == 0)
        {
            if (nmeaBuildBridgedGGA(nmeaSentence, sentenceLengthPtr, bufferLength))
                return;
            // GNSS regained a position: compensate it normally
        }
        else
            return;
    }

    // GGA and GNS sentences get modified in the same way
    if (strncmp(sentenceType, "GGA", sizeof(sentenceType)) == 0)
    {
        applyCompensationGGA(nmeaSentence, sentenceLength);
    }
    else if (strncmp(sentenceType, "GNS", sizeof(sentenceType)) == 0)
    {
        applyCompensationGNS(nmeaSentence, sentenceLength);
    }
    else if (strncmp(sentenceType, "RMC", sizeof(sentenceType)) == 0)
    {
        applyCompensationRMC(nmeaSentence, sentenceLength);
    }
    else if (strncmp(sentenceType, "GLL", sizeof(sentenceType)) == 0)
    {
        applyCompensationGLL(nmeaSentence, sentenceLength);
    }
    else
    {
        // This type of sentence does not have lat/lon/alt that needs modification
        return;
    }
}

// Rebuild a GGA that has no position (fix quality 0) from the IM19 position, as fix quality 6 (estimated).
// Returns false, leaving the sentence unchanged, if the GGA has a position or can't be rebuilt.
static bool nmeaBuildBridgedGGA(char *nmeaSentence, size_t *sentenceLength, size_t bufferLength)
{
    //$GNGGA,213441.00,,,,,0,00,99.99,,,,,,*6F
    // Fields: 0 $GNGGA, 1 time, 2 lat, 3 N/S, 4 lon, 5 E/W, 6 quality, 7 satellites, 8 HDOP, 9 altitude,
    // 10 M, 11 undulation, 12 M, 13 correction age, 14 station ID
    const int fieldCount = 15;
    int fieldStart[fieldCount] = {0};
    int fieldLength[fieldCount] = {0};
    int field = 0;
    int length = strnlen(nmeaSentence, *sentenceLength);
    int x;
    for (x = 0; x < length; x++)
    {
        if ((nmeaSentence[x] == ',') || (nmeaSentence[x] == '*'))
        {
            if (field < fieldCount)
                fieldLength[field] = x - fieldStart[field];
            field++;
            if (field < fieldCount)
                fieldStart[field] = x + 1;
            if (nmeaSentence[x] == '*')
                break;
        }
    }
    if ((x >= length) || (field < 9))
        return (false); // No checksum or too few fields

    // Only a GGA without a position is rebuilt
    if ((fieldLength[6] != 1) || (nmeaSentence[fieldStart[6]] != '0'))
        return (false);

    // The IM19 height is above the ellipsoid: the undulation from the last GGA with a position converts it
    if (previousGGAUndulation < -9900.0)
        return (false);

    double tiltLatitude;
    double tiltLongitude;
    double tiltAltitude;
    if (tiltPositionGet(&tiltLatitude, &tiltLongitude, &tiltAltitude) == false)
        return (false);

    double altitude = tiltAltitude - previousGGAUndulation;
    if (settings.outputTipAltitude == false)
        altitude += (settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0;

    char latitude[strlen("10511.12345678") + 1];
    char longitude[strlen("10511.12345678") + 1];
    coordinateConvertInput(fabs(tiltLatitude), COORDINATE_INPUT_TYPE_DDMM, latitude, sizeof(latitude));
    coordinateConvertInput(fabs(tiltLongitude), COORDINATE_INPUT_TYPE_DDDMM, longitude, sizeof(longitude));

    char newSentence[150];
    int newLength = snprintf(newSentence, sizeof(newSentence), "%.*s,%.*s,%s,%c,%s,%c,6,%.*s,%.*s,%.4f,M,%.4f,M,,",
                             fieldLength[0], &nmeaSentence[fieldStart[0]], // $GNGGA
                             fieldLength[1], &nmeaSentence[fieldStart[1]], // Time
                             latitude, (tiltLatitude < 0) ? 'S' : 'N', longitude, (tiltLongitude < 0) ? 'W' : 'E',
                             fieldLength[7], &nmeaSentence[fieldStart[7]], // Satellites
                             fieldLength[8], &nmeaSentence[fieldStart[8]], // HDOP
                             altitude, previousGGAUndulation);
    if ((newLength <= 0) || (newLength + 6 >= (int)sizeof(newSentence)))
        return (false);

    // XOR the characters between '$' and '*'
    uint8_t crc = 0;
    for (int i = 1; i < newLength; i++)
        crc ^= newSentence[i];
    newLength += snprintf(&newSentence[newLength], sizeof(newSentence) - newLength, "*%02X\r\n", crc);

    if ((size_t)newLength + 1 > bufferLength)
        return (false);

    memcpy(nmeaSentence, newSentence, newLength + 1); // Include the zero termination
    *sentenceLength = newLength;

    if (settings.enableImuCompensationDebug == true && !inMainMenu)
        systemPrintf("Bridged GGA:\r\n%s", nmeaSentence);
    return (true);
}

// Add an HDT sentence with the IM19 heading after a GGA sentence. *sentenceLength is updated.
void nmeaAppendHeading(char *nmeaSentence, size_t *sentenceLength, size_t bufferLength)
{
    if ((settings.enableHeadingOutput == false) || (*sentenceLength < 7))
        return;
    if (strncmp(&nmeaSentence[3], "GGA", 3) != 0)
        return;

    float heading;
    if (tiltHeadingGet(&heading) == false)
        return;

    // Use the talker ID of the GGA sentence
    char hdt[32];
    int length = snprintf(hdt, sizeof(hdt), "$%c%cHDT,%.1f,T", nmeaSentence[1], nmeaSentence[2], heading);
    uint8_t crc = 0;
    for (int i = 1; i < length; i++)
        crc ^= hdt[i];
    length += snprintf(&hdt[length], sizeof(hdt) - length, "*%02X\r\n", crc);

    if (*sentenceLength + length + 1 > bufferLength)
        return;
    memcpy(&nmeaSentence[*sentenceLength], hdt, length + 1); // Include the zero termination
    *sentenceLength += length;

    // An iPhone connected through the Apple Accessory gets the GGA through iAP2 and the HDT through the
    // EA Session
    accessoryAddEASessionData(hdt, length);
}

// Modify a GGA sentence with tilt compensation
void applyCompensationGGA(char *nmeaSentence, int sentenceLength)
{
    //$GNGGA,213441.00,4005.41769994,N,10507.40740734,W,1,12,99.99,1602.348,M,-21.3612,M,,*4C
    const int latitudeComma = 2;
    const int longitudeComma = 4;
    const int altitudeComma = 9;
    const int undulationComma = 11;

    applyCompensationCommon(nmeaSentence, sentenceLength, "GGA", &latitudeComma, &longitudeComma, &altitudeComma, &undulationComma);
}

// Modify a GNS sentence with tilt compensation
void applyCompensationGNS(char *nmeaSentence, int sentenceLength)
{
    //$GNGNS,024034.00,4004.73854216,N,11614.19720023,E,ANAAA,28,0.8,1589.4793,-8.4923,,,S*48
    const int latitudeComma = 2;
    const int longitudeComma = 4;
    const int altitudeComma = 9;
    const int undulationComma = 10;

    applyCompensationCommon(nmeaSentence, sentenceLength, "GNS", &latitudeComma, &longitudeComma, &altitudeComma, &undulationComma);
}

// Modify a GLL sentence with tilt compensation
void applyCompensationGLL(char *nmeaSentence, int sentenceLength)
{
    // GLL only needs to be changed in tilt mode
    if (tiltIsCorrecting() == false)
        return;

    //$GNGLL,4005.41769994,N,10507.40740734,W,214210.00,A,A*6D
    const int latitudeComma = 1;
    const int longitudeComma = 3;

    applyCompensationCommon(nmeaSentence, sentenceLength, "GLL", &latitudeComma, &longitudeComma);
}

// Modify a RMC sentence with tilt compensation
void applyCompensationRMC(char *nmeaSentence, int sentenceLength)
{
    // RMC only needs to be changed in tilt mode
    if (tiltIsCorrecting() == false)
        return;

    //$GNRMC,214210.00,A,4005.41769994,N,10507.40740734,W,0.000,,070923,,,A,V*01
    const int latitudeComma = 3;
    const int longitudeComma = 5;

    applyCompensationCommon(nmeaSentence, sentenceLength, "RMC", &latitudeComma, &longitudeComma);
}

// Given a NMEA sentence, modify the sentence to use the latest tilt-compensated lat/lon/alt
// Modifies the sentence directly. Updates sentence CRC
// Note that the IM19 IMU outputs height above ellipsoid, not orthometric height
// We need to subtract the Geoidal separation (undulation) to convert height above ellipsoid back into
// orthometric height (altitude above mean sea level)
// See issue: https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues/334
// https://support.virtual-surveyor.com/support/solutions/articles/1000261349-the-difference-between-ellipsoidal-geoid-and-orthometric-elevations-
// For GLL and RMC, altitudeComma and undulationComma are nullptr
// Four possible compensations:
// If tilt is active, and outputTipAltitude is enabled, then subtract undulation from IMU altitude, and
// apply LLA compensation.
// If tilt is active, and outputTipAltitude is disabled, then subtract undulation from IMU altitude, and
// add pole+ARP. I.e. output altitude as if the pole were vertical.
// If tilt is off, and outputTipAltitude is enabled, then subtract pole+ARP from altitude.
// If tilt is off, and outputTipAltitude is disabled, then pass GNSS data without modification.
// See issues:
//   https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues/334
//   https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues/343
//   https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues/1112
void applyCompensationCommon(char *nmeaSentence, int sentenceLength, const char *nmeaType,
                           const int *latitudeComma, const int *longitudeComma,
                           const int *altitudeComma, const int *undulationComma)
{
    uint8_t latitudeStart = 0;
    uint8_t latitudeStop = 0;
    uint8_t longitudeStart = 0;
    uint8_t longitudeStop = 0;
    uint8_t altitudeStart = 0;
    uint8_t altitudeStop = 0;
    uint8_t undulationStart = 0;
    uint8_t undulationStop = 0;
    uint8_t checksumStart = 0;

    // Take one copy of the tilt position and use it for the whole sentence. This runs in the GNSS read
    // task, so it must never touch tiltSensor: loop() may delete it at any time. Using a single copy also
    // keeps lat, lon and alt from different IM19 updates out of the same sentence.
    double tiltLatitude;
    double tiltLongitude;
    double tiltAltitude;
    bool tiltCorrecting = tiltPositionGet(&tiltLatitude, &tiltLongitude, &tiltAltitude);

    if (settings.enableImuCompensationDebug == true && !inMainMenu)
        systemPrintf("Original %s:\r\n%s\r\n", nmeaType, nmeaSentence);

    int commaCount = 0;
    for (int x = 0; x < strnlen(nmeaSentence, sentenceLength); x++) // Assumes sentence is null terminated
    {
        if (nmeaSentence[x] == ',')
        {
            commaCount++;
            if (commaCount == *latitudeComma)
                latitudeStart = x + 1;
            if (commaCount == *latitudeComma + 1)
                latitudeStop = x;
            if (commaCount == *longitudeComma)
                longitudeStart = x + 1;
            if (commaCount == *longitudeComma + 1)
                longitudeStop = x;
            if (altitudeComma)
            {
                if (commaCount == *altitudeComma)
                    altitudeStart = x + 1;
                if (commaCount == *altitudeComma + 1)
                    altitudeStop = x;
                if (undulationComma)
                {
                    if (commaCount == *undulationComma)
                        undulationStart = x + 1;
                    if (commaCount == *undulationComma + 1)
                        undulationStop = x;
                }
            }
        }
        if (nmeaSentence[x] == '*')
        {
            checksumStart = x;
            break;
        }
    }

    bool commasOk = (latitudeStart > 0) && (latitudeStop > 0)
                    && (longitudeStart > 0) && (longitudeStop > 0);
    if (altitudeComma)
    {
        commasOk &= (altitudeStart > 0) && (altitudeStop > 0);
        if (undulationComma)
            commasOk &= (undulationStart > 0) && (undulationStop > 0);
        else
            commasOk = false; // If we have altitudeComma, we must also have undulationComma
    }
    commasOk &= checksumStart > 0;

    if (!commasOk)
    {
        systemPrintf("applyCompensationCommon: %s delineator not found\r\n", nmeaType);
        return;
    }

    char altitudeStr[strlen("-1602.3481") + 1]; // 4 decimals
    char undulationStr[strlen("-1602.3481") + 1]; // 4 decimals
    float altitude;
    float undulation;

    if (altitudeComma)
    {
        // Extract the altitude
        strncpy(altitudeStr, &nmeaSentence[altitudeStart], altitudeStop - altitudeStart);
        altitude = (float)atof(altitudeStr);

        if (undulationComma)
        {
            // Extract the undulation
            strncpy(undulationStr, &nmeaSentence[undulationStart], undulationStop - undulationStart);
            undulation = (float)atof(undulationStr);

            // If this is GGA, store the undulation so we can compare in GNS
            if (strncmp(nmeaType, "GGA", sizeof(nmeaType)) == 0)
                previousGGAUndulation = undulation;

            // IM19 always uses WGS-84 (from GGA)
            // GNS can use an alternate reference datum
            // If this is GNS, check if the undulation matches GGA
            // If it doesn't match - because the reference datum is different -
            // adjust the undulation so that our corrected height will be correct
            const float undulationMismatchThreshold_m = 0.1;
            if ((previousGGAUndulation > -9900.0) // Check if previousGGAUndulation has been recorded
                 && (strncmp(nmeaType, "GNS", sizeof(nmeaType)) == 0) // If this is GNS
                 && (abs(previousGGAUndulation - undulation) > undulationMismatchThreshold_m))
            {
                // If the difference in the undulation is bigger than 10cm
                // (what's a safe threshold to use here?!)
                // then adjust undulation by the difference
                // *** TODO *** - validate this - especially the sign of the difference!
                if (settings.enableImuCompensationDebug == true && !inMainMenu)
                    systemPrintf("GNS undulation (%.4f) does not match GGA undulation (%.4f)\r\n",
                                    undulation, previousGGAUndulation);
                float newUndulation = undulation - (previousGGAUndulation - undulation);
                if (settings.enableImuCompensationDebug == true && !inMainMenu)
                    systemPrintf("Adjusting undulation from %.4f to %.4f\r\n",
                                    undulation, newUndulation);
                undulation = newUndulation;
            }
        }
    }

    char newSentence[150] = {0};

    if (sizeof(newSentence) < sentenceLength)
    {
        systemPrintf("applyCompensationCommon: %s newSentence not big enough!\r\n", nmeaType);
        return;
    }

    char coordinateStringDDMM[strlen("10511.12345678") + 1] = {0}; // UM980 outputs 8 decimals in GGA sentence

    if (tiltCorrecting == true)
    {
        // Add start of message up to latitudeStart
        strncat(newSentence, nmeaSentence, latitudeStart);

        // Convert tilt-compensated latitude to DDMM
        // This will add 8 decimal places - which may need to be adjusted to match GNSS
        coordinateConvertInput(abs(tiltLatitude), COORDINATE_INPUT_TYPE_DDMM, coordinateStringDDMM,
                               sizeof(coordinateStringDDMM));

        // Check if latitude length has changed
        if (strlen(coordinateStringDDMM) != (latitudeStop - latitudeStart))
        {
            if (settings.enableImuCompensationDebug == true && !inMainMenu)
                systemPrintf("Compensated latitude length needs to be %s by %d: %s\r\n",
                             strlen(coordinateStringDDMM) > (latitudeStop - latitudeStart) ?
                             "truncated" : "padded",
                             abs((int)strlen(coordinateStringDDMM) - (latitudeStop - latitudeStart)),
                             coordinateStringDDMM);
        }

        // Add tilt-compensated Latitude
        strncat(newSentence, coordinateStringDDMM, sizeof(newSentence) - 1);

        // We can't allow the message length to change. Truncate if needed
        while (strlen(newSentence) > latitudeStop)
            *(newSentence + strlen(newSentence) - 1) = 0; // Move the NULL terminator

        // We can't allow the message length to change. Pad with zeros if needed
        while (strlen(newSentence) < latitudeStop)
            strncat(newSentence, "0", sizeof(newSentence) - 1);

        // Add interstitial between end of lat and beginning of lon
        strncat(newSentence, nmeaSentence + latitudeStop, longitudeStart - latitudeStop);

        // Convert tilt-compensated longitude to DDDMM
        // This will add 8 decimal places - which may need to be adjusted to match GNSS
        coordinateConvertInput(abs(tiltLongitude), COORDINATE_INPUT_TYPE_DDDMM, coordinateStringDDMM,
                               sizeof(coordinateStringDDMM));

        // Check if longitude length has changed
        if (strlen(coordinateStringDDMM) != (longitudeStop - longitudeStart))
        {
            if (settings.enableImuCompensationDebug == true && !inMainMenu)
                systemPrintf("Compensated longitude length needs to be %s by %d: %s\r\n",
                             strlen(coordinateStringDDMM) > (longitudeStop - longitudeStart) ?
                             "truncated" : "padded",
                             abs((int)strlen(coordinateStringDDMM) - (longitudeStop - longitudeStart)),
                             coordinateStringDDMM);
        }

        // Add tilt-compensated Longitude
        strncat(newSentence, coordinateStringDDMM, sizeof(newSentence) - 1);

        // We can't allow the message length to change. Truncate if needed
        while (strlen(newSentence) > longitudeStop)
            *(newSentence + strlen(newSentence) - 1) = 0; // Move the NULL terminator

        // We can't allow the message length to change. Pad with zeros if needed
        while (strlen(newSentence) < longitudeStop)
            strncat(newSentence, "0", sizeof(newSentence) - 1);

        // Note: the comma after the longitude has not yet been added
    }
    else // No tilt compensation, no changes to the lat/lon
    {
        // Add start of message up to longitudeStop
        // longitudeStop is the position of the comma after the longitude
        // The following line does not copy the comma
        strncat(newSentence, nmeaSentence, longitudeStop);
    }

    // If altitudeComma is nullptr, copy the remainder, add the CRC and return
    if (altitudeComma == nullptr)
    {
        // Copy the remainder of the message from the longitudeStop comma to the asterix
        strncat(newSentence, nmeaSentence + longitudeStop, checksumStart - longitudeStop);

        // From: http://engineeringnotes.blogspot.com/2015/02/generate-crc-for-nmea-strings-arduino.html
        byte CRC = 0; // XOR chars between '$' and '*'
        for (byte x = 1; x < strlen(newSentence); x++)
            CRC = CRC ^ newSentence[x];

        // Convert CRC to string, add * and CR LF
        snprintf(coordinateStringDDMM, sizeof(coordinateStringDDMM), "*%02X\r\n", CRC);

        // Add CRC
        strncat(newSentence, coordinateStringDDMM, sizeof(newSentence) - 1);

        // Overwrite the original NMEA
        strncpy(nmeaSentence, newSentence, sentenceLength);

        if (settings.enableImuCompensationDebug == true && !inMainMenu)
            systemPrintf("Compensated %s:\r\n%s\r\n", nmeaType, nmeaSentence);

        return;
    }

    // Add interstitial between end of lon and beginning of alt
    strncat(newSentence, nmeaSentence + longitudeStop, altitudeStart - longitudeStop);

    // Calculate newAltitude based on tilt mode and outputTipAltitude setting
    float newAltitude = 0;
    if (tiltCorrecting == true)
    {
        // If tilt is active and outputTipAltitude is disabled, then subtract undulation from IMU altitude
        // and add pole+ARP. I.e. output altitude as if the pole were vertical.
        if (settings.outputTipAltitude == false)
        {
            newAltitude = tiltAltitude - undulation +
                          ((settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);

            if (settings.enableImuCompensationDebug == true && !inMainMenu)
                systemPrintf("Navi altitude (%.4f) - undulation (%.4f) + pole length (%.4f) + APC (%.4f) = %.4f\r\n",
                             tiltAltitude,
                             undulation,
                             settings.antennaHeight_mm / 1000.0,
                             settings.antennaPhaseCenter_mm / 1000.0,
                             newAltitude);
        }
        // If tilt is active and outputTipAltitude is enabled, then subtract undulation from IMU altitude
        else if (settings.outputTipAltitude == true)
        {
            newAltitude = tiltAltitude - undulation;

            if (settings.enableImuCompensationDebug == true && !inMainMenu)
                systemPrintf("Navi altitude (%.4f) - undulation (%.4f) = %.4f\r\n",
                             tiltAltitude,
                             undulation,
                             newAltitude);
        }
    }
    else
    {
        // If tilt is off and outputTipAltitude is enabled, then assume the pole is vertical and
        // subtract pole+ARP from altitude
        if (settings.outputTipAltitude == true)
        {
            newAltitude = altitude - ((settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);

            if (settings.enableImuCompensationDebug == true && !inMainMenu)
                systemPrintf("altitude (%.4f) - (pole length (%.4f) + APC (%.4f)) = %.4f\r\n",
                             altitude,
                             settings.antennaHeight_mm / 1000.0,
                             settings.antennaPhaseCenter_mm / 1000.0,
                             newAltitude);
        }

        // If tilt is off and outputTipAltitude is disabled, then we should not be here
        else if (settings.outputTipAltitude == false)
        {
            newAltitude = altitude; // Nothing to do

            if (settings.enableImuCompensationDebug == true && !inMainMenu)
                systemPrintln("altitude unchanged");
        }
    }

    // Convert altitude double to string
    // Add 4 decimal places - which may need to be adjusted to match GNSS
    snprintf(coordinateStringDDMM, sizeof(coordinateStringDDMM), "%0.4f", newAltitude);

    // Check if altitude length has changed
    if (strlen(coordinateStringDDMM) != (altitudeStop - altitudeStart))
    {
        if (settings.enableImuCompensationDebug == true && !inMainMenu)
            systemPrintf("Compensated altitude length needs to be %s by %d: %s\r\n",
                            strlen(coordinateStringDDMM) > (altitudeStop - altitudeStart) ?
                            "truncated" : "padded",
                            abs((int)strlen(coordinateStringDDMM) - (altitudeStop - altitudeStart)),
                            coordinateStringDDMM);
    }

    // Add tilt-compensated Altitude
    strncat(newSentence, coordinateStringDDMM, sizeof(newSentence) - 1);

    // We can't allow the message length to change. Truncate if needed
    // altitudeStop is the position of the comma.
    while (strlen(newSentence) > altitudeStop)
        *(newSentence + strlen(newSentence) - 1) = 0; // Move the NULL terminator

    // We can't allow the message length to change. Pad with zeros if needed
    while (strlen(newSentence) < altitudeStop)
        strncat(newSentence, "0", sizeof(newSentence) - 1);

    // Add remainder of the sentence up to checksum
    strncat(newSentence, nmeaSentence + altitudeStop, checksumStart - altitudeStop);

    // From: http://engineeringnotes.blogspot.com/2015/02/generate-crc-for-nmea-strings-arduino.html
    byte CRC = 0; // XOR chars between '$' and '*'
    for (byte x = 1; x < strlen(newSentence); x++)
        CRC = CRC ^ newSentence[x];

    // Convert CRC to string, add * and CR LF
    snprintf(coordinateStringDDMM, sizeof(coordinateStringDDMM), "*%02X\r\n", CRC);

    // Add CRC
    strncat(newSentence, coordinateStringDDMM, sizeof(newSentence) - 1);

    // Overwrite the original NMEA
    strncpy(nmeaSentence, newSentence, sentenceLength);

    if (settings.enableImuCompensationDebug == true && !inMainMenu)
        systemPrintf("Compensated %s:\r\n%s\r\n", nmeaType, nmeaSentence);
}

// Force tilt detection
void tiltForceDetectionReboot()
{
    // Force the tilt detection
    settings.detectedTilt = false;
    settings.testedTilt = false;
    recordSystemSettings();

    // Reboot the system
    systemReset();
}

// Determine if a tilt sensor is available or not
// Records outcome to NVM
void tiltDetect()
{
    int x;

    // Only test housings that may have a tilt sensor on board
    if (variantHousingProperties->tiltPossible == false)
        return;

    // Skip test if previously detected as present
    if (settings.detectedTilt == true)
    {
        present.imu_im19 = true; // Allow tiltUpdate() to run
        return;
    }

    // Test for tilt only once
    if (settings.testedTilt == true)
        return;

    // Skip test if the FacetFP GNSS is unknown. The tilt sensor is reached through the GNSS, so leave testedTilt
    // clear and test on the next boot that finds the GNSS
    if (productVariant == RTK_FACET_FP)
    {
        if (settings.detectedGnssReceiver == GNSS_RECEIVER_UNKNOWN)
        {
            systemPrintln("FacetFP GNSS is unknown. Skipping tilt autodetection");
            return;
        }
    }

    systemPrintln("Beginning tilt autodetection");
    displayTiltAutodetect(0);

    // Locally instantiate the library and hardware so it will release on exit
    IM19 *tiltSensor;

    tiltSensor = new IM19();

    // On Facet FP, ESP UART2 is connected to SW3, then UART3 of the GNSS (where a tilt module resides, if populated)
    HardwareSerial SerialTiltTest(2); // Use UART2 on the ESP32 to communicate with IMU

    // Confirm SW3 is in the correct position
    gpioExpanderSelectImu();

    // We must start the serial port before handing it over to the library
    SerialTiltTest.begin(115200, SERIAL_8N1, pin_IMU_RX, pin_IMU_TX);

    if (settings.enableImuDebug == true)
        tiltSensor->enableDebugging(); // Print all debug to Serial

    // The IM19 requires ~2.5s from power up before it responds
    // The library will try twice with a 250ms
    // If communication fails, retry after a 3s timeout
    uint8_t maxTries = 2;
    for (x = 0; x < maxTries; x++)
    {
        if (tiltSensor->begin(SerialTiltTest) == true)
        {
            present.imu_im19 = true; // Allow tiltUpdate() to run
            settings.detectedTilt = true;
            gnssConfigure(GNSS_CONFIG_TILT); // Request receiver to use new settings
            break;
        }

        if (x < (maxTries - 1))
            delay(3000);
    }

    // Check for tilt sensor not detected
    if (x == maxTries)
    {
        delete tiltSensor;
        tiltSensor = nullptr;
    }

    SerialTiltTest.end(); // Release UART2 for reuse

    if (settings.detectedTilt == true)
        systemPrintln("Tilt sensor detected");
    else
    {
        systemPrintln("Tilt sensor not detected");
        displayTiltNotDetected(2000);
    }

    settings.testedTilt = true; // Record this test so we don't do it again
    recordSystemSettings();
    return;
}

// Handle the file creation and tear down the for the firmware update process.
bool imuCreatePassthroughFile()
{
    return createFileLfs("/updateImuFirmware.txt");
}
bool imuCheckPassthroughFile()
{
    return fileExistsLfs("/updateImuFirmware.txt");
}
bool imuRemovePassthroughFile()
{
    return removeFileLfs("/updateImuFirmware.txt");
}

void imuBeginFirmwareUpdate()
{
    // Flag that we are in direct connect mode
    inDirectConnectMode = true;

    // Paint IMU Update
    paintImuUpdate();

    systemPrintln();
    systemPrintln("Entering IM19 direct connect for firmware update");
    systemPrintln("Disconnect this terminal connection");
    systemPrintln("Use the python tool to update the firmware:");
    systemPrintln("Baudrate: 115200bps. Parity: None.");
    systemPrintln("Press the power button to return to normal operation");
    systemPrintf("Or send %s to return to normal operation without a button\r\n", DIRECT_CONNECT_EXIT_SEQUENCE);

    systemFlush(); // Complete prints

    // Use UART2 on the ESP32 to communicate with the IMU
    // Shown as UART2 on these schematics: Torch, Facet FP
    beginUart2Serial();
    if (SerialForTilt == nullptr)
        return;

    // The IM19 update relies on the AT+UPDATE_APP command which is only available during normal runtime.
    // Don't enter the bootloader.
    // imuEnterBootloader(); // Push DR_BOOT pin high and reset the IMU

    delay(50);

    // Clear out any data from the serial buffer before entering the echo mode
    while (Serial.available())
        Serial.read();

    // Push any incoming ESP32 UART2 to the IM19 and vice versa
    // Infinite loop until button is pressed
    task.endDirectConnectMode = false;
    while (task.endDirectConnectMode == false)
    {
        if (Serial.available()) // Note: use if, not while
        {
            uint8_t data = Serial.read();
            SerialForTilt->write(data);
            directConnectCheckExit(data);
        }

        if (SerialForTilt->available()) // Note: use if, not while
            Serial.write(SerialForTilt->read());

        // Button task will set task.endDirectConnectMode true
    }

    // Remove the special file.
    imuRemovePassthroughFile();

    systemFlush(); // Complete prints

    ESP.restart();
}

// Reset the GNSS/IMU module ahead of entering the bootloader.
// On Flex modules, the IMU reset is tied to the GNSS reset
void imuReset()
{
    if (productVariant == RTK_TORCH)
    {
        digitalWrite(pin_GNSS_DR_Reset, LOW); // Tell UM980 and DR to reset
        delay(50);
        digitalWrite(pin_GNSS_DR_Reset, HIGH);
    }
    else if (productVariant == RTK_FACET_FP)
    {
        gpioExpanderImuReset(); // Drive the GNSS reset pin low to reset both GNSS and IMU
        delay(50);
        gpioExpanderImuBoot();
    }
    else
        systemPrintln("Uncaught imuReset()");
}

// Below are the functions necessary for firmware upgrading the IM19
//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-
// IM19 bootloader state.
//
// im19FrameMap is a small bitmap (one bit per 256 byte frame) that mirrors what the
// IM19 last told us it received. It is required by the wire protocol itself, not an
// optimization we chose to add: after every pass the IM19 replies to FRAME_TYPE_CPL
// with a FRAME_TYPE_REQ frame whose payload IS that bitmap (see im19CheckResponse()
// / FRAME_TYPE_REQ in code/upgrade.c). Without recording it we would have no way to
// tell "fully received" from "still missing some frames", and no way to know which
// bytes to send on a retry - we'd be forced to either trust an unverified flash (risk
// of bricking the IM19) or blindly resend the whole file every retry.
//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

// IM19 bootloader wire protocol (268 byte frames: 12 byte header + 256 byte payload).
// Ported from the reference implementation in code/upgrade.c.
#define IM19_FRAME_HEADER 0xAA55
#define IM19_FRAME_TYPE_BIN 0x01 // host -> IM19 : one 256 byte chunk of the firmware image
#define IM19_FRAME_TYPE_REQ 0x02 // IM19 -> host : bitmap of frames received so far (sent in response to CPL)
#define IM19_FRAME_TYPE_CPL 0x03 // host -> IM19 : "that's every frame I have, tell me what you're missing"
#define IM19_FRAME_TYPE_RDY 0x04 // host -> IM19 : "you have everything, boot it" / IM19 -> host : "already booting"
#define IM19_FRAME_PAYLOAD_SIZE 256
#define IM19_FRAME_TOTAL_SIZE 268
#define IM19_FRAME_MAP_SIZE 256 // bitmap bytes -> supports up to 2048 frames (512KB firmware image)

// Delay after each frame is put on the wire, giving the IM19 bootloader time to parse
// and flash it before the next one arrives. The wire protocol has no per-frame ACK, so
// this is a blind pacing value (ported from the vendor's SleepMs(50) in upgrade.c) -
// tune it empirically on hardware: lower it, then watch how many frames the IM19
// reports missing at the end. The existing retry path only re-fetches what's missing,
// so occasional drops are safe; a delay set too low just means more retry passes.
static const uint32_t IM19_FRAME_PACING_MS = 100; // Works - 0.1% frame failure.
// static const uint32_t IM19_FRAME_PACING_MS = 75; // Works - 42% frame failure.
// static const uint32_t IM19_FRAME_PACING_MS = 50; // Original mfg timeout. 87% frame failure.
//  static const uint32_t IM19_FRAME_PACING_MS = 30; // Works - 94% frame failure.
// static const uint32_t IM19_FRAME_PACING_MS = 15; // Works in test sketch. Partial fail in RTK Everywhere.

// How long to wait for the IM19 to reply after CPL. After the last frame lands, the
// IM19 still has to finish flashing it and scan every received frame to build its
// reply bitmap.
static const uint32_t IM19_CPL_RESPONSE_TIMEOUT_MS = 500;
static const int IM19_CPL_RESPONSE_RETRIES = 30; // up to IM19_CPL_RESPONSE_RETRIES * IM19_CPL_RESPONSE_TIMEOUT_MS total

static uint8_t *im19FrameMap = nullptr; // bit set = IM19 has confirmed receipt of that frame
static uint32_t im19TotalFrames;
static uint32_t im19NextFrameID;
static size_t im19StartByte;
static size_t im19LastByte;

static const int im19MaxAttempts = 10;

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

static void im19ReleaseBuffers()
{
    if (im19FrameMap != nullptr)
    {
        free(im19FrameMap);
        im19FrameMap = nullptr;
    }
}

static bool im19AllocateBuffers()
{
    im19ReleaseBuffers();

    im19FrameMap = (uint8_t *)malloc(IM19_FRAME_MAP_SIZE);
    if (im19FrameMap == nullptr)
        return false;
    return true;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

static uint16_t im19BufToUint16(const uint8_t *buffer)
{
    return (uint16_t)(buffer[0] | (buffer[1] << 8));
}

static uint32_t im19BufToUint32(const uint8_t *buffer)
{
    return (uint32_t)(buffer[0] | (buffer[1] << 8) | (buffer[2] << 16) | (buffer[3] << 24));
}

static uint32_t im19CheckSum(const uint8_t *frame)
{
    uint16_t type = im19BufToUint16(&frame[2]);
    uint32_t id = im19BufToUint32(&frame[8]);
    uint32_t check = type + id;
    for (int i = 12; i < IM19_FRAME_TOTAL_SIZE; i++)
        check += frame[i];
    return check;
}

static void im19BuildFrame(uint16_t type, uint32_t id, uint8_t *frame)
{
    frame[0] = (IM19_FRAME_HEADER >> 0) & 0xFF;
    frame[1] = (IM19_FRAME_HEADER >> 8) & 0xFF;

    frame[2] = (type >> 0) & 0xFF;
    frame[3] = (type >> 8) & 0xFF;

    frame[8] = (id >> 0) & 0xFF;
    frame[9] = (id >> 8) & 0xFF;
    frame[10] = (id >> 16) & 0xFF;
    frame[11] = (id >> 24) & 0xFF;

    uint32_t check = im19CheckSum(frame);
    frame[4] = (check >> 0) & 0xFF;
    frame[5] = (check >> 8) & 0xFF;
    frame[6] = (check >> 16) & 0xFF;
    frame[7] = (check >> 24) & 0xFF;
}

// Sends a command frame (CPL to ask what's missing, or RDY to tell the IM19 to boot).
static void im19SendCmdFrame(uint16_t cmd, uint32_t frameTotal)
{
    uint8_t frame[IM19_FRAME_TOTAL_SIZE] = {0};
    if (cmd == IM19_FRAME_TYPE_RDY)
    {
        uint32_t num = frameTotal / 8, mod = frameTotal % 8;
        for (uint32_t i = 0; i < num; i++)
            frame[12 + i] = 0xFF;
        if (mod > 0)
            frame[12 + num] = 0xFF >> (8 - mod);
    }
    im19BuildFrame(cmd, 0xFFFFFFFF, frame);
    SerialForTilt->write(frame, sizeof(frame));
    SerialForTilt->flush();
    delay(IM19_FRAME_PACING_MS);
}

// Waits for a response frame from the IM19. On FRAME_TYPE_REQ, copies the IM19's
// received-frame bitmap into frameMap. Returns the frame type, or -1 on timeout/garbage.
static int im19CheckResponse(uint8_t *frameMap, uint32_t timeoutMs)
{
    uint8_t buf[350]; // a little slack past one frame (268B) in case of a leading garbage byte
    SerialForTilt->setTimeout(timeoutMs);
    int buf_len = SerialForTilt->readBytes(buf, sizeof(buf));
    uint8_t *p = buf;

    while (buf_len >= IM19_FRAME_TOTAL_SIZE)
    {
        if (im19BufToUint16(p + 0) != IM19_FRAME_HEADER || im19BufToUint32(p + 4) != im19CheckSum(p))
        {
            p++;
            buf_len--;
            continue;
        }

        switch (im19BufToUint16(p + 2))
        {
        case IM19_FRAME_TYPE_REQ:
            memcpy(frameMap, p + 12, IM19_FRAME_MAP_SIZE);
            return IM19_FRAME_TYPE_REQ;
        case IM19_FRAME_TYPE_RDY:
            return IM19_FRAME_TYPE_RDY;
        default:
            return -1;
        }
    }
    return -1;
}

// True if every frame in [0, totalFrame) is marked present in frameMap.
static bool im19AllFramesPresent(const uint8_t *frameMap, uint32_t totalFrame)
{
    for (uint32_t frame = 0; frame < totalFrame; frame++)
    {
        uint8_t bit = 0x01 << (frame % 8);
        if ((frameMap[frame / 8] & bit) == 0)
            return false;
    }
    return true;
}

static bool im19FindStr(const uint8_t *buf, int buf_len, const char *str)
{
    int str_len = strlen(str);
    for (int i = 0; i <= buf_len - str_len; i++)
    {
        if (memcmp(buf + i, str, str_len) == 0)
            return true;
    }
    return false;
}

// Sends an AT command and waits (with retries) for the expected response substring.
static bool im19SendATCommand(const char *cmd, const char *response, int retries)
{
    uint8_t buf[256];
    while (retries--)
    {
        SerialForTilt->write((const uint8_t *)cmd, strlen(cmd));
        delay(50);
        SerialForTilt->setTimeout(50);
        int buf_len = SerialForTilt->readBytes(buf, sizeof(buf));
        if ((buf_len > 0) && im19FindStr(buf, buf_len, response))
            return true;
    }
    return false;
}

// Hardware-resets the GNSS/IMU module ahead of entering the bootloader.
static void im19ResetImu()
{
    if (productVariant == RTK_TORCH)
    {
        // ESP32 UART2 is connected directly to IM19 UART1

        gpioGnssReset();
        delay(50);
        gpioGnssBoot();
    }
    else if (productVariant == RTK_FACET_FP)
    {
        // On FP, confirm SW3 is in the correct position
        // linking ESP32 UART2 to IMU UART1 on Flex Module (Flex UART3)
        gpioExpanderSelectImu();

        // On FP, the GNSS and IMU reset is shared
        // Putting the LG290P Flex Module into reset can bring down the I2C bus
        // so we need to perfrom a very quick reset
        gpioExpanderGnssResetFast();
    }
    else
    {
        reportFatalError("im19ResetImu: unknown product variant");
    }
}

#ifdef  COMPILE_FIRMWARE_UPDATE

// Puts the IM19 into its bootloader and gets ready to receive frames for a file of
// 'fileBytes' bytes. Mallocs nothing - the frame map is a fixed, small static buffer.
bool im19UpdateFirmwareBegin(size_t fileBytes)
{
    uint32_t totalFrames = (fileBytes + IM19_FRAME_PAYLOAD_SIZE - 1) / IM19_FRAME_PAYLOAD_SIZE;
    if (totalFrames > (uint32_t)IM19_FRAME_MAP_SIZE * 8)
    {
        systemPrintf("Firmware image too large for the IM19 update protocol (%lu bytes).\r\n", fileBytes);
        return false;
    }

    memset(im19FrameMap, 0, IM19_FRAME_MAP_SIZE);
    im19TotalFrames = totalFrames;

    for (int retry = 0; retry < 3; retry++)
    {
        imuReset();
        delay(1000);
        while (SerialForTilt->available()) // Ensure the RX buffer is clear
            SerialForTilt->read();
        if (im19SendATCommand("AT+UPDATE_APP\r\n", "OK", 5))
            return true;
    }
    return false;
}

// Feeds a chunk of firmware bytes (any length, any alignment) to the IM19. Internally
// groups them into 256 byte protocol frames and sends each as it fills.
bool im19UpdateFirmware(const uint8_t * data, uint32_t numBytes)
{
    uint8_t frame[IM19_FRAME_TOTAL_SIZE] = {0};

    // Add the payload to the frame
    memcpy(&frame[12], data, numBytes);
    if (numBytes < IM19_FRAME_PAYLOAD_SIZE)
        memset(&frame[12 + numBytes], 0, IM19_FRAME_PAYLOAD_SIZE - numBytes);
    im19BuildFrame(IM19_FRAME_TYPE_BIN, im19NextFrameID, frame);

    // Send the firmware bytes to the IM19
    SerialForTilt->write(frame, sizeof(frame));
    SerialForTilt->flush(); // Block until the frame is actually on the wire, not just queued
    delay(IM19_FRAME_PACING_MS);

    // Account for this frame
    im19NextFrameID++;
    return true;
}

// Tells the IM19 "that's every frame I have" and handles its reply. Returns SUCCESS
// once the IM19 confirms it received everything and has booted the new image, RETRY
// if it reports missing frames (caller should re-request just those and call again),
// or FAILED if the IM19 never responds.
Im19UpdateResult im19UpdateFirmwareEnd(const OTA_TARGET * target)
{
    im19SendCmdFrame(IM19_FRAME_TYPE_CPL, im19TotalFrames);

    int retry = IM19_CPL_RESPONSE_RETRIES;
    while (retry--)
    {
        int response = im19CheckResponse(im19FrameMap, IM19_CPL_RESPONSE_TIMEOUT_MS);

        if (response == IM19_FRAME_TYPE_RDY)
        {
            Im19UpdateResult result = im19VerifyFirmwareRunning() ? IM19_UPDATE_SUCCESS : IM19_UPDATE_FAILED;
            return result;
        }

        if (response == IM19_FRAME_TYPE_REQ)
        {
            if (im19AllFramesPresent(im19FrameMap, im19TotalFrames))
            {
                im19SendCmdFrame(IM19_FRAME_TYPE_RDY, im19TotalFrames);
                Im19UpdateResult result = im19VerifyFirmwareRunning() ? IM19_UPDATE_SUCCESS : IM19_UPDATE_FAILED;
                return result;
            }
            return IM19_UPDATE_RETRY;
        }
    }

    // The IM19 never acknowledged the CPL frame. It may still have written the image
    // and rebooted - the flash write can outlast our response timeout. Check the
    // running version before declaring failure.
    Im19UpdateResult result = im19VerifyFirmwareVersion(target) ? IM19_UPDATE_SUCCESS : IM19_UPDATE_FAILED;
    return result;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-
// WiFi streaming: pulls bytes from the URL and feeds them to the IM19 update state
// machine above. A retry only re-requests (via HTTP Range) the byte ranges the IM19
// says it's still missing - the rest of the file is never re-downloaded or re-sent.
//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

//----------------------------------------
// Reads packetBytes from an already-open HTTP stream and feeds them to the device,
// reporting progress as it goes.
//
// The generic process is:
// 1) Call the updateFirmwareBegin function to erase the flash on the device
// 2) Call firmwareUpdateProgressReset to initialize the progress bar and set
//    the file size
// 3) Loop reading firmware from the stream and writing it to the device, call
//    firmwareUpdateProgressCallback to update the progress bar
// 4) Call the updateFirmwareEnd function to complete the flash write operation
// 5) Display any error message
// 6) Return the flash update success status (true/false) to the flash update
//    routine
// 7) The flash update routine display the final flash update operation status
//
// The IM19 differs because it supports a block retry mechansim, the differences
// are:
// 1) The updateFirmwareBegin routine is called in the im19FirmwareUpdate routine
//    instead of in im19StreamFirmware
// 2) The updateFirmwareEnd routine is called in the im19FirmwareUpdate routine
//    instead of in im19StreamFirmware
// 3) After calling updateFirmwareEnd, the code determines if any blocks are
//    missing.  If so, im19FirmwareUpdate calls im19StreamMissingRanges to send
//    the missing blocks.
// 4) Upon successful completion, hard failure or to many retries, the flash
//    write status is displayed by the im19FirmwareUpdate routine
// 5) im19ArrayFlashUpdate is a stripped down version of im19FirmwareUpdate
//----------------------------------------
bool im19StreamFirmware(const char * subsystem,
                        const char * chip,
                        NetworkClient * stream,
                        size_t fileBytes,
                        uint8_t * buffer,
                        size_t packetBytes)
{
    size_t remainingBytes;
    bool success;

    do
    {
        remainingBytes = fileBytes;
        success = false;

        // Display the parameters
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
        {
            systemPrintf("fileBytes: %d\r\n", fileBytes);
            systemPrintf("packetBytes: %d\r\n", packetBytes);
        }

        // Initialize the progress bar
        firmwareUpdateProgressReset(fileBytes);

        // Loop until all data has been transferred or another error occurs.
        // HTTPS conections remain open even after the data has been transferred
        // and HTTP connections close after data has been transferred but some
        // may still be available.  Only test the network connection when no
        // data is available.
        unsigned long lastDataTime = millis();
        size_t validData = 0;
        while (remainingBytes > 0)
        {
            // Wait until some data is available
            size_t availableBytes = stream->available();
            if (availableBytes == 0)
            {
                // Verify network connection
                if (stream->connected() == false)
                {
                    systemPrintln("ERROR: lost connection to network server");
                    break;
                }

                // Check for network timeout
                if ((millis() - lastDataTime) > OTA_DATA_TIMEOUT)
                {
                    systemPrintln("ERROR: Timed out waiting for data");
                    break;
                }
                yield();
                continue;
            }
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("availableBytes: %d\r\n", availableBytes);

            // Read the received data
            size_t bytesToRead = min(availableBytes, packetBytes - validData);
            int bytesRead = stream->readBytes(&buffer[validData], bytesToRead);
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("bytesRead: %d\r\n", bytesRead);
            if (bytesRead <= 0)
            {
                systemPrintln("ERROR: Failed reading data from network");
                break;
            }
            validData += bytesRead;

            // Fill the packet
            if ((validData < packetBytes) && (validData != remainingBytes))
                continue;

            // Compute the CRC
            tiltCrc = crc32Compute(tiltCrc, buffer, validData);

            // Update this portion of the firmware
            if (im19UpdateFirmware(buffer, validData) == false)
            {
                systemPrintln("ERROR: Failed during write");
                break;
            }

            // Display the progress
            firmwareUpdateProgressCallback(subsystem, chip, validData);

            // Account for this data
            remainingBytes -= validData;
            lastDataTime = millis();
            validData = 0;
        }
        if (remainingBytes)
            break;
        success = true;
    } while (0);

    // Display the number of bytes remaining
    if (remainingBytes && settings.debugFirmwareUpdate)
        systemPrintf("remainingBytes: %d\r\n", remainingBytes);
    return success;
}

//----------------------------------------
// Add the range header to the HTTP request
//----------------------------------------
void im19AddRangeHeader(HTTPClient &https)
{
    char rangeHeader[48];
    snprintf(rangeHeader, sizeof(rangeHeader), "bytes=%lu-%lu", im19StartByte, im19LastByte);
    https.addHeader("Range", rangeHeader);

    // Display the header
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
        systemPrintf("Range: %s\r\n", rangeHeader);
}

//----------------------------------------
// Re-downloads the range and streams it to the IM19.
//----------------------------------------
static bool im19StreamRange(const char * subsystem,
                            const char * chip,
                            const char * url,
                            size_t startByte,
                            size_t numBytes,
                            uint8_t * buffer,
                            size_t packetBytes)
{
    HTTPClient https;
    NetworkClientSecure secureClient;
    NetworkClient * stream;
    bool success;

    // Display the parameters
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
    {
        systemPrintf("startByte: 0x%08x (%d)\r\n", startByte, startByte);
        systemPrintf("numBytes: 0x%08x (%d)\r\n", numBytes, numBytes);
        systemPrintf("packetBytes: %d\r\n", packetBytes);
    }

    success = true;
    if (url)
    {
        // Set the range bounds (inclusive)
        im19StartByte = startByte;
        im19LastByte = startByte + numBytes - 1;

        // Connect to the web server and get the file size and stream
        success = serverConnectUsingUrl(subsystem,
                                        chip,
                                        url,
                                        secureClient,
                                        stream,
                                        https,
                                        im19AddRangeHeader,
                                        HTTP_CODE_PARTIAL_CONTENT,
                                        numBytes);
    }

    // Stream the data
    if (success)
        success = im19StreamFirmware(subsystem,
                                     chip,
                                     stream,
                                     numBytes,
                                     buffer,
                                     packetBytes);

    // Done with the web server
    https.end();
    return success;
}

//----------------------------------------
// Walks im19FrameMap for runs of missing frames and re-requests just those byte
// ranges from the source URL, instead of re-streaming the entire firmware image.
//----------------------------------------
static bool im19StreamMissingRanges(const char * subsystem,
                                    const char * chip,
                                    const char * url,
                                    uint8_t * buffer,
                                    size_t packetBytes)
{
    bool success = true;

    if (im19TotalFrames == 0)
        return success;

    // Count the number of missing frames
    uint32_t totalMissingFrames = 0;
    for (uint32_t i = 0; i < im19TotalFrames; i++)
    {
        if ((im19FrameMap[i / 8] & (0x01 << (i % 8))) == 0)
            totalMissingFrames++;
    }

    // Count and display the missing frames
    if (totalMissingFrames && settings.debugFirmwareUpdate)
    {
        int32_t previousFrame = -1;
        for (int32_t i = 0; i < im19TotalFrames; i++)
        {
            if ((im19FrameMap[i / 8] & (0x01 << (i % 8))) == 0)
            {
                if (previousFrame < 0)
                    previousFrame = i;
            }
            else
            {
                if (previousFrame >= 0)
                {
                    if ((previousFrame + 1) == i)
                        systemPrintf("Frame #: %d\r\n", previousFrame);
                    else
                        systemPrintf("Frame # %d - %d\r\n", previousFrame, i - 1);
                }
                previousFrame = -1;
            }
        }
    }

    // Determine if any frames are misssing
    if (totalMissingFrames)
    {
        uint32_t missingRateTenthsPct = 0;
        missingRateTenthsPct = (totalMissingFrames * 10 * 100 + (im19TotalFrames / 2)) / im19TotalFrames;

        systemPrintf("%s firmware update missed %d frames (%d.%d%%)\r\n",
                     chip, totalMissingFrames,
                     missingRateTenthsPct / 10, missingRateTenthsPct % 10);

        uint32_t frame = 0;
        while (frame < im19TotalFrames)
        {
            // Walk the bitmap of received frames to find the next missed frame
            uint8_t bit = 0x01 << (frame % 8);
            if (im19FrameMap[frame / 8] & bit)
            {
                frame++;
                continue;
            }

            // Walk the bitmap of received frames to find the next received frame
            uint32_t runStart = frame;
            while (frame < im19TotalFrames && !(im19FrameMap[frame / 8] & (0x01 << (frame % 8))))
                frame++;

            uint32_t startByte = runStart * IM19_FRAME_PAYLOAD_SIZE;
            uint32_t endByte = min(frame * IM19_FRAME_PAYLOAD_SIZE, otaFileBytes);
            size_t fileBytes = endByte - startByte;
            systemPrintf("Requesting frames %lu-%lu (%lu bytes) from source\r\n",
                         runStart, (frame - 1), fileBytes);

            // Send the firmware data to the IM19
            im19NextFrameID = runStart;
            success = im19StreamRange(subsystem,
                                      chip,
                                      url,
                                      startByte,
                                      fileBytes,
                                      buffer,
                                      packetBytes);

            // Stop upon error
            if (success == false)
                break;
        }
    }
    return success;
}

//----------------------------------------
// Confirms the new firmware is running by polling for a response to AT+VERSION.
//----------------------------------------
static bool im19VerifyFirmwareRunning()
{
    delay(5000); // Give the IM19 time to flash and boot the new image
    for (int retry = 0; retry < 3; retry++)
    {
        if (im19SendATCommand("AT+VERSION\r\n", "Version:", 1))
            return true;
        delay(100);
    }
    return false;
}

// Last-ditch check for when the IM19 never acknowledged the CPL frame (no RDY/REQ
// response). The flash write + reboot can outlast our response timeout even though
// the update actually succeeded, so read back the running app version and consider
// the update successful if it matches or exceeds the version we just flashed.
static bool im19VerifyFirmwareVersion(const OTA_TARGET * target)
{
    delay(5000); // Give the IM19 time to finish flashing and boot the new image

    for (int retry = 0; retry < 3; retry++)
    {
        IM19 * tiltSensor = new IM19();
        if (tiltSensor != nullptr)
        {
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                tiltSensor->enableDebugging();

            if (tiltSensor->begin(*SerialForTilt))
            {
                char rawFirmwareVersionStr[32]; // Ex: IM19_H2_B2.2_A11.4.1
                if (tiltSensor->getVersion(rawFirmwareVersionStr, sizeof(rawFirmwareVersionStr)))
                {
                    int major = 0, minor = 0, patch = 0;
                    char *appVersionPtr = strstr(rawFirmwareVersionStr, "A");
                    if (appVersionPtr != nullptr)
                        sscanf(appVersionPtr + 1, "%d.%d.%d", &major, &minor, &patch);

                    if (settings.debugFirmwareUpdate)
                        systemPrintf("IM19 reports version: %s (parsed %d.%d.%d, expecting >= %d.%d.%d)\r\n",
                                     rawFirmwareVersionStr, major, minor, patch,
                                     target->_remoteVersion[0], target->_remoteVersion[1],
                                     target->_remoteVersion[2]);

                    int delta = otaCompareVersions(major, minor, patch, 0, 0,
                                                   target->_remoteVersion[0],
                                                   target->_remoteVersion[1],
                                                   target->_remoteVersion[2],
                                                   target->_remoteVersion[3],
                                                   target->_remoteVersion[4]);
                    if (delta >= 0) // Running version matches or exceeds the target
                    {
                        imuFirmwareVersionInt = (major * 100) + (minor * 10) + patch;
                        if (appVersionPtr != nullptr)
                            snprintf(imuFirmwareVersionStr, sizeof(imuFirmwareVersionStr), "%s", appVersionPtr + 1);
                        delete tiltSensor;
                        return true;
                    }
                }
            }
            delete tiltSensor;
        }

        delay(1000);
    }
    return false;
}

//----------------------------------------
// Initialize the UART that communicates with the IM19
//----------------------------------------
void im19InitUart()
{
    // Initialize the UART communicating with the IM19
    if (SerialForTilt == nullptr)
    {
        SerialForTilt = new HardwareSerial(2);
        if (SerialForTilt == nullptr)
            reportFatalError("Failed to allocate the SerialForTilt port!");
    }
    else
        SerialForTilt->end();

    // NAVI plus raw MEMS output at 100Hz is about 12kB/s. Hold more than a loop() stall's worth.
    SerialForTilt->setRxBufferSize(4096);
    SerialForTilt->begin(115200, SERIAL_8N1, pin_IMU_RX, pin_IMU_TX);
}

//----------------------------------------
// Retransmit missing frames
//----------------------------------------
bool im19RetransmitMissingFrames(const char * subsystem,
                                 const char * chip,
                                 const char * url,
                                 const OTA_TARGET * target,
                                 uint8_t * buffer,
                                 size_t packetBytes)
{
    bool success;

    // Attempt to retransmit missing frames
    success = false;
    for (int attempt = 1; attempt <= im19MaxAttempts; attempt++)
    {
        // Let the device know that the firmware update is complete and get
        // the list of missing frames
        Im19UpdateResult result = im19UpdateFirmwareEnd(target);
        if (result == IM19_UPDATE_SUCCESS)
        {
            // No frames missing, firmware successfully sent to chip
            success = true;
            break;
        }

        // Determine if something worse than missing frames has occurred
        if (result == IM19_UPDATE_FAILED)
        {
            if (im19VerifyFirmwareVersion(target))
            {
                systemPrintf("%s (%s) firmware update validated by firmware version check.\r\n",
                             subsystem, chip);
                success = true;
            }
            else
                systemPrintf("ERROR: %s (%s) firmware update failed: no response from %s.\r\n",
                             subsystem, chip, chip);
            break;
        }

        // IM19_UPDATE_RETRY - the IM19 told us exactly which frames it's missing.
        systemPrintf("Attempt %d: %s (%s) reports missing frames.\r\n",
                     attempt, subsystem, chip);
        if (!im19StreamMissingRanges(subsystem, chip, url, buffer, packetBytes))
        {
            systemPrintf("ERROR: %s (%s) firmware update failed while requesting missing frames.\r\n",
                         subsystem, chip);
            break;
        }
    }

    // Determine if the retry attempts were exhausted
    if (success == false)
        systemPrintf("ERROR: %s (%s) firmware update failed: too many retries.\r\n",
                     subsystem, chip);
    return success;
}

//----------------------------------------
// Updates the IM19 module firmware from the given URL over WiFi.
//
// Structure (see the header comment at the top of the .ino for the general pattern):
//   1. Initialize the UART
//   2. Connect to the web server
//   3. Get the file size
//   4. Get the stream for the file data
//   5. im19UpdateFirmwareBegin() puts the IM19 into its bootloader
//   6. Stream the file once, feeding chunks to im19UpdateFirmware()
//   7. im19UpdateFirmwareEnd() asks the IM19 what it's missing
//   8. If anything is missing:
//      a. Re-request only those byte ranges (im19StreamMissingRanges) rather than
//         re-streaming the whole binary file
//      b. im19UpdateFirmwareEnd() asks the IM19 what it's missing
//      c. Repeat as needed for a few attempts
//   9. Display the final firmware update status
//----------------------------------------
bool im19FirmwareUpdate(const char * subsystem,
                        const char * chip,
                        const char * url,
                        const OTA_TARGET * target,
                        const OTA_SUBSYSTEM_INFO * subsystemInfo,
                        uint8_t * buffer,
                        size_t packetBytes)
{
    size_t fileBytes;
    HTTPClient https;
    NetworkClientSecure secureClient;
    NetworkClient * stream;
    bool success;

    do
    {
        success = false;

        // Allocate the frame map buffer
        if (im19AllocateBuffers() == false)
        {
            systemPrintln("ERROR: Failed to allocate the frame map buffer!");
            break;
        }

        // Verify that a URL was specified
        if(settings.debugFirmwareUpdate)
            systemPrintf("URL: %s\r\n", url ? url : "[nullptr]");
        if ((url == nullptr) || (strlen(url) == 0))
        {
            systemPrintln("ERROR: No URL was specified!");
            break;
        }

        // Display the firmware update being attempted
        displayFirmwareStartUpdate(subsystem);
        otaPrintUpdateStart(subsystem, chip, target, 0);

        // Initialize the UART communicating with the IM19
        im19InitUart();

        // Connect to the web server and get the file size and stream
        if (serverConnectUsingUrl(subsystem,
                                  chip,
                                  url,
                                  secureClient,
                                  stream,
                                  https,
                                  nullptr,
                                  HTTP_CODE_OK,
                                  fileBytes) == false)
        {
            break;
        }
        otaFileBytes = fileBytes;

        // Validate the file size
        if (fileBytes != target->_fileBytes)
        {
            systemPrintf("ERROR: File size has changed, expecting %d bytes, actual %d bytes\r\n",
                         target->_fileBytes, fileBytes);
            break;
        }

        // Erase the device and prepare it for a firmware update
        systemPrintf("%s (%s) entering bootloader mode...\r\n", subsystem, chip);
        if (im19UpdateFirmwareBegin(fileBytes) == false)
        {
            systemPrintf("ERROR: %s (%s) did not respond to the bootloader entry command.\r\n",
                         subsystem, chip);
            break;
        }
        systemPrintf("%s (%s) is in bootloader mode.\r\n", subsystem, chip);

        // Initialize the CRC to be computed over the entire firmware image
        tiltCrc = 0;

        // Set the initial frame
        im19NextFrameID = 0;

        // Start the firmware update and display any streaming errors
        if (im19StreamFirmware(subsystem,
                               chip,
                               stream,
                               fileBytes,
                               buffer,
                               packetBytes) == false)
        {
            break;
        }

        // Validate the computed CRC matches the expected CRC
        if (tiltCrc != target->_crc)
        {
            systemPrintf("Expected CRC: 0x%08x, File CRC: 0x%08x\r\n",
                         target->_crc, tiltCrc);
            systemPrintln("ERROR: File has changed, CRC does not match!");
            break;
        }

        // Attempt to retransmit missing frames
        if (im19RetransmitMissingFrames(subsystem, chip, url, target, buffer, packetBytes) == false)
            break;
        success = true;
    } while (0);

    // Attempt to display the firmware version
    im19GetVersionString(subsystem, chip);

    // Display the firmware update status
    systemPrintln(otaEqualSigns);
    if (success)
        systemPrintf("%s (%s) firmware update completed successfully\r\n", subsystem, chip);
    else
        systemPrintf("%s (%s) firmware update failed!\r\n", subsystem, chip);
    systemPrintln(otaEqualSigns);

    // Release the resources
    im19ReleaseBuffers();
    https.end();

    return success;
}

//----------------------------------------
// Sends AT+VERSION and copies the returned "Version:" line into imuFirmwareVersionStr.
// Returns true if "Version:" is seen in the response
//----------------------------------------
bool im19GetVersionString(const char * subsystem, const char * chip)
{
    int imuFirmwareVersionInt;
    char imuFirmwareVersionStr[32];    // Ex: IM19_H2_B2.2_A11.4.1
    bool success = false;
    IM19 * tiltSensor = nullptr;
    do
    {
        imuReset();
        delay(5000);

        // Initialize the UART communicating with the IM19
        im19InitUart();

        tiltSensor = new IM19();
        if (tiltSensor == nullptr)
        {
            systemPrintf("ERROR: %s (%s) firmware upload fail to allocate tiltSensor\r\n",
                         subsystem, chip);
            break;
        }

        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            tiltSensor->enableDebugging(); // Print all debug to Serial

        if (tiltSensor->begin(*SerialForTilt) == false) // Give the serial port over to the library
        {
            systemPrintf("%s (%s) firmware version not available\r\n", subsystem, chip);
            break;
        }

        success = true;
        success &= tiltSensor->getAppVersion(imuFirmwareVersionInt);
        char rawFirmwareVersionStr[32]; // Ex: IM19_H2_B2.2_A11.4.1
        success &= tiltSensor->getVersion(rawFirmwareVersionStr, sizeof(rawFirmwareVersionStr));

        // Pull the pure number app version out of the full version string Ex: IM19_H2_B2.2_A11.4.1 -> 11.4.1
        char *appVersionPtr = strstr(rawFirmwareVersionStr, "A");
        if (appVersionPtr != nullptr)
            snprintf(imuFirmwareVersionStr, sizeof(imuFirmwareVersionStr), "%s", appVersionPtr + 1);
        else
        {
            systemPrintf("IM19 App Version not found in full version string\r\n",
                         subsystem, chip);
            imuFirmwareVersionStr[0] = '\0';
        }

        if (settings.debugFirmwareUpdate)
            systemPrintf("%s (%s) Full Version: %s\r\n", subsystem, chip, rawFirmwareVersionStr);
        systemPrintf("%s (%s) firmware: %s\r\n", subsystem, chip, imuFirmwareVersionStr);
    } while (0);
    if (tiltSensor)
        delete tiltSensor;
    return success;
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-
// End of IM19 firmware update functions.

#endif  // COMPILE_FIRMWARE_UPDATE
#endif  // COMPILE_IM19_IMU
