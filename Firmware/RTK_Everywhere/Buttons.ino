/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
Buttons.ino
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

uint8_t dualButton_lastReleased = 255; // Track which button on the Facet FP was pressed last
const uint8_t dualButton_power = gpioExpander_io7 + 1;
const uint8_t dualButton_function = dualButton_power + 1;

// User has pressed the power button to turn on the system
// Was it an accidental bump or do they really want to turn on?
// Let's make sure they continue to press for 500ms
void powerOnCheck()
{
    powerPressedStartTime = millis();
    if (pin_powerButton != PIN_UNDEFINED)
        if (digitalRead(pin_powerButton) == LOW)
            delay(500);

    if (FIRMWARE_VERSION_MAJOR == 99)
    {
        // Do not check button if this is a locally compiled developer firmware
    }
    else
    {
        if (pin_powerButton != PIN_UNDEFINED)
            if (digitalRead(pin_powerButton) != LOW)
                powerDown(false); // Power button tap. Returning to off state.
    }

    powerPressedStartTime = 0; // Reset var to return to normal 'on' state
}

// If we have a power button tap, or if the display is not yet started (no I2C!)
// then don't display a shutdown screen
void powerDown(bool displayInfo)
{
    // e-paper goes straight to the powered off screen - one full update, no 2 s message
    if ((displayInfo == true) && (present.display_type != DISPLAY_184x88))
    {
        displayShutdown();
        delay(2000);
    }

    if (present.display_type == DISPLAY_184x88)
    {
        theDisplay->requestFullUpdate(); // Clean image - it stays on the panel with the power off
        displayPoweredOff();             // Logo, POWERED OFF, model and ID - held on the panel with zero power
        while (theDisplay->isBusy())
            ; // Do nothing
        theDisplay->deepSleep();
    }

    // Disable SD card use
    endSD(false, false);

    gnss->standby(); // Put the GNSS into standby - if possible

    // Prevent other tasks from logging, even if access to the microSD card was denied
    online.logging = false;

    if (present.peripheralPowerControl == true)
        peripheralsOff();

    systemPrintln("Device powered down");
    systemFlush();

    beepWaitWhileBusy(1000); // Let the power off sound finish

    if (present.fastPowerOff == true)
    {
        pinMode(pin_powerFastOff, OUTPUT); // Ensure pin is an output
        digitalWrite(pin_powerFastOff, present.invertedFastPowerOff ? HIGH : LOW);
    }

    while (1)
    {
        // Platforms with power control won't get here
        // Postcard will get here if the battery is too low

        systemPrintln("Device powered down");
        delay(5000);

        checkBatteryLevels(); // Force check so you see battery level immediately at power on

        // Restart if charging has gotten us high enough
        if (batteryLevelPercent > 5 && batteryChargingPercentPerHour > 0.5)
            ESP.restart();
    }
}

// Update the status of the button library
// Or read the GPIO expander and update the button state arrays
void buttonRead()
{
    // Check power button
    if (online.powerButton == true)
        powerBtn->read();

    if (online.functionButton == true)
        functionBtn->read();

    // Check directional pad once interrupt has occurred
    if (gpioExpanderGpioWasChanged())
    {
        // Get all the pins in one read
        uint8_t currentState = gpioExpanderGetInput() & 0b00011111; // Mask the five buttons. Ignore SD detect

        if (currentState != gpioExpander_previousState)
        {
            for (int x = 0; x < 8; x++)
            {
                uint8_t previousStateBit = (gpioExpander_previousState >> x) & 0b1;
                uint8_t currentStateBit = (currentState >> x) & 0b1;

                // Check for a new press
                if (previousStateBit == GPIO_EXPANDER_BUTTON_RELEASED &&
                    currentStateBit == GPIO_EXPANDER_BUTTON_PRESSED)
                    gpioExpander_holdStart[x] = millis();

                // Or a new release?
                if (previousStateBit == GPIO_EXPANDER_BUTTON_PRESSED &&
                    currentStateBit == GPIO_EXPANDER_BUTTON_RELEASED)
                {
                    gpioExpander_wasReleased[x] = true;
                    gpioExpander_holdStart[x] = 0; // Mark button as not held
                }
            }
        }

        gpioExpander_previousState = currentState; // Update previous state
    }
}

// Developer builds: a button release can be injected from the USB serial console, '{' for the function (or only)
// button and '}' for the power button, to test the display menus without pressing buttons. The pad has five
// buttons, so the spare entries of gpioExpander_wasReleased[] hold the injected releases: no new RAM.
const uint8_t buttonInjectFunction = 5;
const uint8_t buttonInjectPower = 6;

void buttonInjectRelease(bool powerButton)
{
    gpioExpander_wasReleased[powerButton ? buttonInjectPower : buttonInjectFunction] = true;
    systemPrintf("BTN,%s,%lu\r\n", powerButton ? "P" : "F", millis());
}

// Check if a previously pressed button has been released
bool buttonReleased()
{
    bool wasReleased = false;

    if (ENABLE_DEVELOPER)
    {
        bool dualButtons = (online.functionButton == true) && (online.powerButton == true);
        if (gpioExpander_wasReleased[buttonInjectFunction] == true)
        {
            gpioExpander_wasReleased[buttonInjectFunction] = false;
            if (dualButtons)
                dualButton_lastReleased = dualButton_function;
            wasReleased = true;
        }
        if (gpioExpander_wasReleased[buttonInjectPower] == true)
        {
            gpioExpander_wasReleased[buttonInjectPower] = false;
            if (dualButtons)
                dualButton_lastReleased = dualButton_power;
            wasReleased = true;
        }
    }

    // If this system has only one button (Facet mosaic, Torch, Torch X2) and it
    // was released, return true.

    // If this system has a function (Facet FP) or mode (EVK) button and it was released,
    // return true. If this system has a power button as well (Facet FP), and it was released, return true.

    // If this system has multiple buttons (Postcard possibly), return true if any were released

    if (online.functionButton == true)
    {
        if (functionBtn->wasReleased() == true)
        {
            dualButton_lastReleased = dualButton_function;
            wasReleased = true;
        }
    }

    if (online.powerButton == true)
    {
        if (powerBtn->wasReleased() == true)
        {
            dualButton_lastReleased = dualButton_power;
            wasReleased = true;
        }
    }

    // Check directional pad
    if (online.gpioExpanderButtons == true)
    {
        // Check for any button press on the directional pad
        for (int buttonNumber = 0; buttonNumber < 5; buttonNumber++)
        {
            if (gpioExpanderButtonReleased(buttonNumber) == true)
            {
                gpioExpander_lastReleased = buttonNumber;
                wasReleased = true;
            }
        }
    }

    return (wasReleased);
}

// Given a button number, check if a previously pressed button has been released
// gpioExpander_wasReleased[] is updated by buttonRead()
// Call buttonRead() before calling buttonReleased()
bool gpioExpanderButtonReleased(uint8_t buttonNumber)
{
    // Check directional pad
    if (online.gpioExpanderButtons == true)
    {
        if (gpioExpander_wasReleased[buttonNumber] == true)
        {
            // Clear release mark
            gpioExpander_wasReleased[buttonNumber] = false;
            return (true);
        }
    }

    return (false);
}

// Check if the power button has been pressed for a certain amount of time
bool powerButtonPressedFor(uint16_t maxTime)
{
    // Check single button
    if (online.powerButton == true)
        return (powerBtn->pressedFor(maxTime));

    return (false);
}

// Return the last button pressed found using buttonReleased()
// Returns 255 if no button pressed yet
uint8_t buttonLastPressed()
{
    if (online.functionButton == true && online.powerButton == true)
        return (dualButton_lastReleased);

    if (online.gpioExpanderButtons == true)
        return (gpioExpander_lastReleased);

    return (255);
}
