/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
Display.ino
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

//----------------------------------------
// Constants
//----------------------------------------

// A bitfield is used to flag which icon needs to be illuminated
// systemState will dictate most of the icons needed

// The radio area (top left corner of display) has three spots for icons
// Left/Center/Right
// Left Radio spot
#define ICON_WIFI_SYMBOL_0_LEFT (1 << 0)   //  0,  0
#define ICON_WIFI_SYMBOL_1_LEFT (1 << 1)   //  0,  0
#define ICON_WIFI_SYMBOL_2_LEFT (1 << 2)   //  0,  0
#define ICON_WIFI_SYMBOL_3_LEFT (1 << 3)   //  0,  0
#define ICON_BT_SYMBOL_LEFT (1 << 4)       //  0,  0
#define ICON_MAC_ADDRESS (1 << 5)          //  0,  3
#define ICON_ESPNOW_SYMBOL_0_LEFT (1 << 6) //  0,  0
#define ICON_ESPNOW_SYMBOL_1_LEFT (1 << 7) //  0,  0
#define ICON_ESPNOW_SYMBOL_2_LEFT (1 << 8) //  0,  0
#define ICON_ESPNOW_SYMBOL_3_LEFT (1 << 9) //  0,  0
#define ICON_DOWN_ARROW_LEFT (1 << 10)     //  0,  0
#define ICON_UP_ARROW_LEFT (1 << 11)       //  0,  0
#define ICON_BLANK_LEFT (1 << 12)          //  0,  0

// Center Radio spot
#define ICON_MAC_ADDRESS_2DIGIT (1 << 13) //  13,  3
#define ICON_BT_SYMBOL_CENTER (1 << 14)   //  10,  0
#define ICON_DOWN_ARROW_CENTER (1 << 15)  //  0,  0
#define ICON_UP_ARROW_CENTER (1 << 16)    //  0,  0

// Right Radio Spot
#define ICON_WIFI_SYMBOL_0_RIGHT (1 << 17) // center, 0
#define ICON_WIFI_SYMBOL_1_RIGHT (1 << 18) // center, 0
#define ICON_WIFI_SYMBOL_2_RIGHT (1 << 19) // center, 0
#define ICON_WIFI_SYMBOL_3_RIGHT (1 << 20) // center, 0
#define ICON_BASE_TEMPORARY (1 << 21)      // center,  0
#define ICON_BASE_FIXED (1 << 22)          // center,  0
#define ICON_DYNAMIC_MODEL (1 << 24)       // 27,  0
#define ICON_DOWN_ARROW_RIGHT (1 << 25)    // center,  0
#define ICON_UP_ARROW_RIGHT (1 << 26)      // center,  0
#define ICON_BLANK_RIGHT (1 << 27)         // center,  0

// Left + Center Radio spot
#define ICON_IP_ADDRESS (1 << 28)

// Right top
#define ICON_BATTERY (1 << 0) // 45,  0

// Left center
#define ICON_CROSS_HAIR (1 << 1)      //  0, 18
#define ICON_CROSS_HAIR_DUAL (1 << 2) //  0, 18

// Right center
#define ICON_HORIZONTAL_ACCURACY (1 << 3) // 16, 20

// Left bottom
#define ICON_SIV_ANTENNA (1 << 4)       //  2, 35
#define ICON_SIV_ANTENNA_LBAND (1 << 5) //  2, 35

// Right bottom
#define ICON_LOGGING (1 << 6) // right, bottom

// Left center
#define ICON_CLOCK (1 << 7)
#define ICON_CLOCK_ACCURACY (1 << 8)

// Right top
#define ICON_ETHERNET (1 << 9)

// Right bottom
#define ICON_LOGGING_NTP (1 << 10)

// Left bottom
#define ICON_ANTENNA_SHORT (1 << 11)
#define ICON_ANTENNA_OPEN (1 << 12)

// Icon positions
enum ICON_POSITION_t
{
    ICON_POSITION_LEFT = 0,
    ICON_POSITION_CENTER,
    ICON_POSITION_RIGHT,
    ICON_POSITION_184x88,
    ICON_POSITION_MAX
};

// WiFi icons
const iconProperty *wifiIconTable[ICON_POSITION_MAX][5]{
    //          0                       1                       2                       3
    {&WiFiSymbol0Left64x48, &WiFiSymbol1Left64x48, &WiFiSymbol2Left64x48, &WiFiSymbol3Left64x48, &WiFiSymbol3Left64x48},
    {&WiFiSymbol0128x64, &WiFiSymbol1128x64, &WiFiSymbol2128x64, &WiFiSymbol3128x64, &WiFiSymbol3128x64},
    {&WiFiSymbol0Right64x48, &WiFiSymbol1Right64x48, &WiFiSymbol2Right64x48, &WiFiSymbol3Right64x48, &WiFiSymbol3Right64x48},
    {&WiFiSymbol0184x88, &WiFiSymbol1184x88, &WiFiSymbol2184x88, &WiFiSymbol3184x88, &WiFiSymbolNC184x88},
};
//----------------------------------------
// Locals
//----------------------------------------

// Fonts
#include <res/qw_fnt_31x48.h>
#include <res/qw_fnt_5x7.h>
#include <res/qw_fnt_8x16.h>
#include <res/qw_fnt_largenum.h>
#include <res/qw_ep_fnt_31x48.h>
#include <res/qw_ep_fnt_5x7.h>
#include <res/qw_ep_fnt_8x16.h>
#include <res/qw_ep_fnt_10x20.h>
#include <res/qw_ep_fnt_largenum.h>

// Icons
#include "icons.h"

void paintLogging(std::vector<iconPropertyBlinking> *iconList, bool pulse = true, bool NTP = false); // Header

//----------------------------------------
// HYBRID_DISPLAY implementation
//----------------------------------------
bool HYBRID_DISPLAY::begin(TwoWire &wirePort, uint8_t address)
{
    if (_isOLED)
        return _oled->begin(wirePort, address);
    else
        return _epaper->begin(wirePort, address);
}
uint8_t HYBRID_DISPLAY::getWidth(void)
{
    if (_isOLED)
        return _oled->getWidth();
    else
        return _epaper->getWidth();
}
uint8_t HYBRID_DISPLAY::getHeight(void)
{
    if (_isOLED)
        return _oled->getHeight();
    else
        return _epaper->getHeight();
}
bool HYBRID_DISPLAY::reset(bool clearDisplay)
{
    if (_isOLED)
        return _oled->reset(clearDisplay);
    else
    {
        // If not in deep sleep, wait for any previous display calls to complete
        if (!theDisplay->_inDeepSleep)
        {
            unsigned long startTime = millis();
            while (_epaper->isBusy() && ((millis() - startTime) < 3000))
                delay(10);
        }
        bool retVal = _epaper->reset();
        theDisplay->_inDeepSleep = false;
        return retVal;
    }
}
void HYBRID_DISPLAY::display(bool partial, bool dirtyOnly)
{
    if (_isOLED)
        _oled->display();
    else
    {
        // Nothing has changed since the last push - leave the panel alone
        if (partial && _pushedValid && (_frameHash == _pushedHash))
            return;
        _pushedHash = _frameHash;
        _pushedValid = true;

        // If not in deep sleep, wait for any previous display calls to complete
        if (!theDisplay->_inDeepSleep)
        {
            unsigned long startTime = millis();
            while (_epaper->isBusy() && ((millis() - startTime) < 3000))
                delay(10);
        }
        _epaper->display(partial, dirtyOnly);
        theDisplay->_inDeepSleep = false;
    }
}
void HYBRID_DISPLAY::fullUpdate(void)
{
    display(false, false); // Full update, send all pixels
    _lastFullUpdate = millis();
    _forceFullUpdate = false;
    _fullUpdateWanted = false;
}
void HYBRID_DISPLAY::displayNothing(void)
{
    if ((_displayContent == NOTHING) && (_forceFullUpdate == false))
        display(true); // Partial update if already displaying nothing, dirty pixels only
    else
    {
        _displayContent = NOTHING;
        fullUpdate(); // Full update on first call - this image stays on the panel with the power off
    }
}
void HYBRID_DISPLAY::displaySplash(void)
{
    // The e-paper library's begin() has just done a full update to white, so the splash only
    // needs a partial update
    if (_forceFullUpdate)
        fullUpdate();
    else if (_displayContent == SPLASH)
        display(true); // Partial update if already displaying splash, dirty pixels only
    else
        display(true, false); // Partial update on first call, send all pixels
    _displayContent = SPLASH;
}
void HYBRID_DISPLAY::displayMessage(void)
{
    // displayMessage is called during firmware update. It needs a full-update timer
    const unsigned long fullUpdateEvery_ms = 60000;
    if (_forceFullUpdate)
        fullUpdate();
    else if (_displayContent == MESSAGE)
    {
        if ((millis() - _lastFullUpdate) > fullUpdateEvery_ms)
            fullUpdate(); // Time for a full update
        else
            display(true); // Partial update, dirty pixels only
    }
    else
        display(true, false); // Partial update on first call, send all pixels
    _displayContent = MESSAGE;
}
// True when the next displayRegular() will be a full update
bool HYBRID_DISPLAY::fullUpdateDue(void)
{
    if (_forceFullUpdate)
        return true;
    if (dtSuppressFullUpdate() || _holdFullUpdates)
        return false; // DisplayTest.ino ghosting test, or the setup menu - partial updates only
    unsigned long sinceFullUpdate = millis() - _lastFullUpdate;
    return (_fullUpdateWanted && (sinceFullUpdate > fullUpdateMinimum_ms))
           || (sinceFullUpdate > fullUpdateBackstop_ms);
}
void HYBRID_DISPLAY::displayRegular(void)
{
    if (fullUpdateDue())
        fullUpdate();
    else if (_displayContent == REGULAR)
        display(true); // Partial update, dirty pixels only
    else
        display(true, false); // Partial update on first call, send all pixels
    _displayContent = REGULAR;
    // displayUpdate will put e-paper into deepSleep when needed
}

void HYBRID_DISPLAY::erase(void)
{
    if (_isOLED)
        _oled->erase();
    else
    {
        _epaper->erase();
        _frameHash = 2166136261UL; // New frame
        if (_capture)
            memset(_capture, 0, 184 * 88 / 8);
    }
}
void HYBRID_DISPLAY::invert(bool bInvert)
{
    if (_isOLED)
        _oled->invert(bInvert);
}
void HYBRID_DISPLAY::flipVertical(bool bFlip)
{
    if (_isOLED)
        _oled->flipVertical(bFlip);
}
void HYBRID_DISPLAY::flipHorizontal(bool bFlip)
{
    if (_isOLED)
        _oled->flipHorizontal(bFlip);
}
void HYBRID_DISPLAY::setFont(QwiicFont &theFont, QwiicEpFont &theEpFont)
{
    if (_isOLED)
        _oled->setFont(theFont);
    else
    {
        hashValue(&theEpFont);
        _epaper->setFont(theEpFont);
    }
}
void HYBRID_DISPLAY::setDrawMode(grRasterOp_t rop, grEpRasterOp_t eprop)
{
    if (_isOLED)
        _oled->setDrawMode(rop);
    else
    {
        hashValue((uint8_t)eprop);
        _epaper->setDrawMode(eprop);
        _captureXor = (eprop == grEpROPXOR);
    }
}
void HYBRID_DISPLAY::pixel(uint8_t x, uint8_t y, uint8_t clr)
{
    if (_isOLED)
        _oled->pixel(x, y, clr);
    else
    {
        uint8_t args[] = {0, x, y, clr};
        hashBytes(args, sizeof(args));
        _epaper->pixel(x, y, clr);
        capturePixel(x, y, clr != 0);
    }
}
void HYBRID_DISPLAY::line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t clr)
{
    if (_isOLED)
        _oled->line(x0, y0, x1, y1, clr);
    else
    {
        uint8_t args[] = {1, x0, y0, x1, y1, clr};
        hashBytes(args, sizeof(args));
        if (y0 == y1)
            epaperRun(x0, x1, y0, clr);
        else if (x0 == x1)
        {
            for (uint8_t y = min(y0, y1); y <= max(y0, y1); y++)
                epaperRun(x0, x0, y, clr);
        }
        else
        {
            _epaper->line(x0, y0, x1, y1, clr);
            int dx = abs(x1 - x0), dy = abs(y1 - y0);
            int steps = max(dx, dy);
            for (int i = 0; i <= steps; i++)
                capturePixel(x0 + ((x1 - x0) * i + steps / 2) / steps, y0 + ((y1 - y0) * i + steps / 2) / steps,
                             clr != 0);
        }
    }
}
// e-paper: one horizontal run of pixels. The library's vertical runs (drawLineVert(), also used
// for filled rectangles) set extra rows when a run starts and ends inside one 8-row page, so
// e-paper drawing only uses horizontal runs and single pixels.
void HYBRID_DISPLAY::epaperRun(uint8_t x0, uint8_t x1, uint8_t y, uint8_t clr)
{
    if (x0 > x1)
        std::swap(x0, x1);
    if (x0 == x1)
        _epaper->pixel(x0, y, clr);
    else
        _epaper->line(x0, y, x1, y, clr);
    for (uint8_t x = x0; x <= x1; x++)
        capturePixel(x, y, clr != 0);
}
void HYBRID_DISPLAY::rectangle(uint8_t x0, uint8_t y0, uint8_t width, uint8_t height, uint8_t clr)
{
    if (_isOLED)
        _oled->rectangle(x0, y0, width, height, clr);
    else
    {
        uint8_t args[] = {2, x0, y0, width, height, clr};
        hashBytes(args, sizeof(args));
        if ((width == 0) || (height == 0))
            return;
        uint8_t x1 = x0 + width - 1;
        uint8_t y1 = y0 + height - 1;
        epaperRun(x0, x1, y0, clr);
        if (y1 != y0)
            epaperRun(x0, x1, y1, clr);
        for (uint8_t y = y0 + 1; y < y1; y++)
        {
            epaperRun(x0, x0, y, clr);
            if (x1 != x0)
                epaperRun(x1, x1, y, clr);
        }
    }
}
void HYBRID_DISPLAY::rectangleFill(uint8_t x0, uint8_t y0, uint8_t width, uint8_t height, uint8_t clr)
{
    if (_isOLED)
        _oled->rectangleFill(x0, y0, width, height, clr);
    else
    {
        uint8_t args[] = {3, x0, y0, width, height, clr};
        hashBytes(args, sizeof(args));
        if (width == 0)
            return;
        for (uint8_t row = 0; row < height; row++)
            epaperRun(x0, x0 + width - 1, y0 + row, clr);
    }
}
void HYBRID_DISPLAY::bitmap(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t *pBitmap, uint8_t bmp_width, uint8_t bmp_height)
{
    if (_isOLED)
        _oled->bitmap(x0, y0, x1, y1, pBitmap, bmp_width, bmp_height);
    else
    {
        uint8_t args[] = {4, x0, y0, x1, y1, bmp_width, bmp_height};
        hashBytes(args, sizeof(args));
        hashBitmap(pBitmap, bmp_width, bmp_height);
        _epaper->bitmap(x0, y0, x1, y1, pBitmap, bmp_width, bmp_height);
    }
}
void HYBRID_DISPLAY::bitmap(uint8_t x0, uint8_t y0, uint8_t *pBitmap, uint8_t bmp_width, uint8_t bmp_height)
{
    if (_isOLED)
        _oled->bitmap(x0, y0, pBitmap, bmp_width, bmp_height);
    else
    {
        uint8_t args[] = {5, x0, y0, bmp_width, bmp_height};
        hashBytes(args, sizeof(args));
        hashBitmap(pBitmap, bmp_width, bmp_height);
        _epaper->bitmap(x0, y0, pBitmap, bmp_width, bmp_height);
        if (_capture)
        {
            // The library draws every bit: 0 clears in copy mode and leaves the pixel in XOR mode
            for (uint8_t y = 0; y < bmp_height; y++)
                for (uint8_t x = 0; x < bmp_width; x++)
                    capturePixel(x0 + x, y0 + y, pBitmap[x + (y / 8) * bmp_width] & (1 << (y % 8)));
        }
    }
}
void HYBRID_DISPLAY::captureStart(void)
{
    if (_isOLED)
        return;
    if (_capture == nullptr)
        _capture = (uint8_t *)malloc(184 * 88 / 8);
    if (_capture)
        memset(_capture, 0, 184 * 88 / 8);
}
void HYBRID_DISPLAY::capturePrint(void)
{
    if (_capture == nullptr)
        return;
    char line[185];
    systemPrintln("DUMP BEGIN");
    for (uint16_t y = 0; y < 88; y++)
    {
        for (uint16_t x = 0; x < 184; x++)
        {
            uint16_t index = y * 184 + x;
            line[x] = (_capture[index / 8] & (1 << (index % 8))) ? '#' : '.';
        }
        line[184] = 0;
        systemPrintln(line);
    }
    systemPrintln("DUMP END");
    free(_capture);
    _capture = nullptr;
}
void HYBRID_DISPLAY::text(uint8_t x0, uint8_t y0, const char *text, uint8_t clr)
{
    if (_isOLED)
        _oled->text(x0, y0, text, clr);
    else
    {
        uint8_t args[] = {6, x0, y0, clr};
        hashBytes(args, sizeof(args));
        hashBytes(text, strlen(text));
        _epaper->text(x0, y0, text, clr);
    }
}
void HYBRID_DISPLAY::text(uint8_t x0, uint8_t y0, String &text, uint8_t clr)
{
    if (_isOLED)
        _oled->text(x0, y0, text, clr);
    else
    {
        uint8_t args[] = {6, x0, y0, clr};
        hashBytes(args, sizeof(args));
        hashBytes(text.c_str(), text.length());
        _epaper->text(x0, y0, text, clr);
    }
}
void HYBRID_DISPLAY::setCursor(uint8_t x, uint8_t y)
{
    if (_isOLED)
        _oled->setCursor(x, y);
    else
    {
        uint8_t args[] = {7, x, y};
        hashBytes(args, sizeof(args));
        _epaper->setCursor(x, y);
    }
}
void HYBRID_DISPLAY::setXOffset(uint8_t xOffset)
{
    if (_isOLED)
        _oled->setXOffset(xOffset);
}
void HYBRID_DISPLAY::setYOffset(uint8_t yOffset)
{
    if (_isOLED)
        _oled->setYOffset(yOffset);
}
void HYBRID_DISPLAY::setDisplayWidth(uint8_t displayWidth)
{
    if (_isOLED)
        _oled->setDisplayWidth(displayWidth);
}
void HYBRID_DISPLAY::setDisplayHeight(uint8_t displayHeight)
{
    if (_isOLED)
        _oled->setDisplayHeight(displayHeight);
}
void HYBRID_DISPLAY::setPinConfig(uint8_t pinConfig)
{
    if (_isOLED)
        _oled->setPinConfig(pinConfig);
}
void HYBRID_DISPLAY::setPreCharge(uint8_t preCharge)
{
    if (_isOLED)
        _oled->setPreCharge(preCharge);
}
void HYBRID_DISPLAY::setVcomDeselect(uint8_t vcomDeselect)
{
    if (_isOLED)
        _oled->setVcomDeselect(vcomDeselect);
}
void HYBRID_DISPLAY::setContrast(uint8_t contrast)
{
    if (_isOLED)
        _oled->setContrast(contrast);
}
unsigned int HYBRID_DISPLAY::getStringWidth(String &text)
{
    if (_isOLED)
        return _oled->getStringWidth(text);
    else
        return _epaper->getStringWidth(text);
}
unsigned int HYBRID_DISPLAY::getStringWidth(const char *text)
{
    if (_isOLED)
        return _oled->getStringWidth(text);
    else
        return _epaper->getStringWidth(text);
}
size_t HYBRID_DISPLAY::write(uint8_t theChar)
{
    if (_isOLED)
        return _oled->write(theChar);
    else
    {
        hashValue(theChar);
        return _epaper->write(theChar);
    }
}
bool HYBRID_DISPLAY::isBusy(void)
{
    if (_isOLED)
        return false;
    else
    {
        // If already in deep sleep, return true now
        // Don't tie up the I2C bus by checking busy
        if (theDisplay->_inDeepSleep)
            return true;

        // Use yet another timer so we only check isBusy every 50ms (avoid pounding the bus)
        static unsigned long lastBusyCheck = 0;
        const unsigned long checkBusyEvery_ms = 50;
        if ((millis() - lastBusyCheck) > checkBusyEvery_ms)
        {
            lastBusyCheck = millis();

            // This will return true while the e-paper is busy or in deep sleep
            return _epaper->isBusy();
        }
        
        // If we don't perform the isBusy check, return true to avoid calling deepSleep early
        return true;
    }
}
void HYBRID_DISPLAY::deepSleep(bool mode2)
{
    if (!_isOLED)
    {
        // If already in deep sleep, return now
        if (theDisplay->_inDeepSleep)
            return;
        // Wait for any previous display calls to complete
        unsigned long startTime = millis();
        while (_epaper->isBusy() && ((millis() - startTime) < 3000))
            delay(10);
        _epaper->deepSleep(mode2);
        theDisplay->_inDeepSleep = true;
    }
}
size_t HYBRID_DISPLAY::printf(const char *format, ...)
{
    va_list args;
    va_start(args, format);

    va_list args2;
    va_copy(args2, args);
    char buf[vsnprintf(nullptr, 0, format, args) + 1];

    vsnprintf(buf, sizeof buf, format, args2);

    size_t res;
    if (_isOLED)
        res = _oled->print(buf);
    else
    {
        hashBytes(buf, strlen(buf));
        res = _epaper->print(buf);
    }

    va_end(args);
    va_end(args2);
    return res;
}
size_t HYBRID_DISPLAY::print(const char *text)
{
    if (_isOLED)
        return _oled->print(text);
    else
    {
        hashBytes(text, strlen(text));
        return _epaper->print(text);
    }
}
size_t HYBRID_DISPLAY::print(double number, int digits) {
    if (_isOLED)
        return _oled->print(number, digits);
    else
    {
        hashValue(number);
        hashValue(digits);
        return _epaper->print(number, digits);
    }
}
size_t HYBRID_DISPLAY::print(unsigned long n, uint8_t base)
{
    if (_isOLED)
        return _oled->print(n, base);
    else
    {
        hashValue(n);
        hashValue(base);
        return _epaper->print(n, base);
    }
}
size_t HYBRID_DISPLAY::print(unsigned long n)
{
    if (_isOLED)
        return _oled->print(n);
    else
    {
        hashValue(n);
        return _epaper->print(n);
    }
}
size_t HYBRID_DISPLAY::print(float flt, int dp)
{
    if (_isOLED)
        return _oled->print(flt, dp);
    else
    {
        hashValue(flt);
        hashValue(dp);
        return _epaper->print(flt, dp);
    }
}
size_t HYBRID_DISPLAY::print(uint8_t i)
{
    if (_isOLED)
        return _oled->print(i);
    else
    {
        hashValue(i);
        return _epaper->print(i);
    }
}
size_t HYBRID_DISPLAY::print(int i)
{
    if (_isOLED)
        return _oled->print(i);
    else
    {
        hashValue(i);
        return _epaper->print(i);
    }
}
size_t HYBRID_DISPLAY::print(char c)
{
    if (_isOLED)
        return _oled->print(c);
    else
    {
        hashValue(c);
        return _epaper->print(c);
    }
}

//----------------------------------------
// Routines
//----------------------------------------

void beginDisplay(TwoWire *i2cBus)
{
    if (present.display_type == DISPLAY_MAX_NONE)
        return;

    if (i2cBus == nullptr)
        reportFatalError("Illegal display i2cBus");

    uint8_t i2cAddress;
    uint16_t x;
    uint16_t y;

    // Setup the appropriate display

    if (present.display_type == DISPLAY_64x48)
    {
        i2cAddress = kOLEDMicroDefaultAddress;
        if (theDisplay == nullptr)
            theDisplay = new HYBRID_DISPLAY(true);
        if (!theDisplay)
        {
            systemPrintln("ERROR: Failed to allocate the display data structure!\r\n");
            return;
        }

        // Set the display parameters
        theDisplay->setXOffset(kOLEDMicroXOffset);
        theDisplay->setYOffset(kOLEDMicroYOffset);
        theDisplay->setDisplayWidth(kOLEDMicroWidth);
        theDisplay->setDisplayHeight(kOLEDMicroHeight);
        theDisplay->setPinConfig(kOLEDMicroPinConfig);
        theDisplay->setPreCharge(kOLEDMicroPreCharge);
        theDisplay->setVcomDeselect(kOLEDMicroVCOM);
    }

    if (present.display_type == DISPLAY_128x64)
    {
        i2cAddress = kOLEDMicroDefaultAddress;

        if (productVariant == RTK_FACET_FP)
            i2cAddress = 0x3C;

        if (theDisplay == nullptr)
            theDisplay = new HYBRID_DISPLAY(true);
        if (!theDisplay)
        {
            systemPrintln("ERROR: Failed to allocate oled data structure!\r\n");
            return;
        }

        theDisplay->setXOffset(0);         // Set the active area X offset
        theDisplay->setYOffset(0);         // Set the active area Y offset
        theDisplay->setDisplayWidth(128);  // Set the active area width
        theDisplay->setDisplayHeight(64);  // Set the active area height
        theDisplay->setPinConfig(0x12);    // Set COM Pins Hardware Configuration (DAh)
        theDisplay->setPreCharge(0xF1);    // Set Pre-charge Period (D9h)
        theDisplay->setVcomDeselect(0x40); // Set VCOMH Deselect Level (DBh)
        theDisplay->setContrast(0xCF);     // Set Contrast Control for BANK0 (81h)
    }

    if (present.display_type == DISPLAY_184x88)
    {
        i2cAddress = kI2cSsd1681184x88RotatedDefaultAddress;

        if (theDisplay == nullptr)
            theDisplay = new HYBRID_DISPLAY(false);
        if (!theDisplay)
        {
            systemPrintln("ERROR: Failed to allocate e-paper data structure!\r\n");
            return;
        }
    }

    // Display may still be powering up
    // Try multiple times to communicate then display logo
    int maxTries = 3;
    for (int tries = 0; tries < maxTries; tries++)
    {
        if (theDisplay->begin(*i2cBus, i2cAddress) == true)
        {
            online.display = true;

            systemPrintln("Display started");

            if (present.displayInverted == true)
            {
                theDisplay->flipVertical(true);
                theDisplay->flipHorizontal(true);
            }

            // Display the brand logo
            RTKBrandAttribute *brandAttribute = getBrandAttributeFromProductVariant(productVariant);
            theDisplay->erase();

            uint8_t logoWidth = brandAttribute->logoWidth;
            uint8_t logoHeight = brandAttribute->logoHeight;
            const uint8_t *logoPointer = brandAttribute->logoPointer;

            // logoSparkPNT was drawn for the 64 pixel wide displays (Facet mosaic-X5). Use the wider
            // logoSparkPNT_128x64 splash on the 128 and 184 pixel wide displays (Facet FP, Postcard) instead.
            if ((brandAttribute->brand == BRAND_SPARKPNT)
                && ((present.display_type == DISPLAY_128x64)
                    || (present.display_type == DISPLAY_184x88)))
            {
                logoWidth = logoSparkPNT_128x64_Width;
                logoHeight = logoSparkPNT_128x64_Height;
                logoPointer = logoSparkPNT_128x64;
            }

            x = (theDisplay->getWidth() - logoWidth) / 2;
            y = (theDisplay->getHeight() - logoHeight) / 2;
            if (present.display_type == DISPLAY_184x88)
                paintStarting184x88(); // The powered-off screen with STARTING - only the words change
            else
                displayBitmap(x, y, logoWidth, logoHeight, logoPointer);
            theDisplay->displaySplash();
            splashStart = millis();
            return;
        }

        delay(50); // Give display time to startup before attempting again
    }
}

// Keep a message on the display for a while without blocking: displayUpdate() skips the status screen
// until the time has passed, or until a button press forces an update
static uint32_t displayHoldStartMsec;
static uint16_t displayHoldMsec;

// Given the system state, display the appropriate information
void displayUpdate()
{
    static std::vector<iconPropertyBlinking> iconPropertyList; // List of icons to be displayed

    // Update the display if connected
    if (online.display == true)
    {
        static unsigned long lastDisplayUpdate = 0;
        unsigned long displayUpdateInterval = 500; // Update display at 2Hz
        if (present.display_type == DISPLAY_184x88)
            displayUpdateInterval = 2000; // Update e-paper every 2 seconds to extend the display lifetime
        // Leave a held message up until its time has passed
        if (displayHoldMsec && (forceDisplayUpdate == false) && ((millis() - displayHoldStartMsec) < displayHoldMsec))
            return;
        displayHoldMsec = 0;

        if (((millis() - lastDisplayUpdate) > displayUpdateInterval) || (forceDisplayUpdate == true))
        {
            lastDisplayUpdate = millis();
            forceDisplayUpdate = false;

            if (present.displayInverted == false)
                theDisplay->reset(
                    false); // Incase of previous corruption, force re-alignment of CGRAM. Do not init buffers as it
            //  takes time and causes screen to blink.

            dtCaptureStart(); // DisplayTest.ino DUMP - before erase() so the capture starts empty
            theDisplay->erase();

            // DisplayTest.ino boot screens replace the status screen entirely
            if (dtActive() && (dtScenario()->screen == DT_SCREEN_BOOT_LOGO))
            {
                paintBootLogo184x88();
                dtInvertFrame();
                theDisplay->displayRegular();
                dtCapturePrint();
                return;
            }
            if (dtActive() && (dtScenario()->screen == DT_SCREEN_BOOT_INFO))
            {
                paintBootInfo184x88(displayName);
                dtInvertFrame();
                theDisplay->displayRegular();
                dtCapturePrint();
                return;
            }
            if (dtActive() && (dtScenario()->screen == DT_SCREEN_POWERED_OFF))
            {
                paintPoweredOff184x88();
                dtInvertFrame();
                theDisplay->displayRegular();
                dtCapturePrint();
                return;
            }
            if (dtStripTestActive())
            {
                dtPaintStripTest();
                theDisplay->displayRegular();
                return;
            }
            if (dtActive() && (dtScenario()->screen == DT_SCREEN_SHUTDOWN))
            {
                displayShutdown(); // Draws and pushes on its own
                if (dtInverted())
                {
                    dtInvertFrame(); // Then push the inverted copy
                    theDisplay->displayRegular();
                }
                return;
            }

            // e-paper: a change of state earns a full update to clear ghosting. Not when the setup menu
            // opens - its black-and-white flash would delay the menu by seconds. Not between the Configuring
            // and status screens either: epPushStatus() cleans the strip, and the rest of those screens is
            // black on white, which partial updates change cleanly.
            if (present.display_type == DISPLAY_184x88)
            {
                static SystemState previousState = STATE_NOT_SET;
                bool statusOnly = !dtActive() &&
                                  (epStatusState(dtSystemState()) || epConfiguringState(dtSystemState())) &&
                                  (epStatusState(previousState) || epConfiguringState(previousState));
                if ((previousState != STATE_NOT_SET) && (dtSystemState() != previousState) &&
                    (dtSystemState() != STATE_DISPLAY_SETUP) && !statusOnly)
                    theDisplay->fixStateChanged();
                previousState = dtSystemState();
                theDisplay->holdFullUpdates(dtSystemState() == STATE_DISPLAY_SETUP);
            }

            // e-paper rover and base status screens - DisplayEPaper.ino
            if ((present.display_type == DISPLAY_184x88) && epPaintStatus(dtSystemState()))
            {
                if (dtActive() && (dtScenario()->screen == DT_SCREEN_BORDER))
                    drawFrame(); // DisplayTest.ino: mark the panel's outermost pixels
                dtInvertFrame();
                epPushStatus(); // Cleans the strip first when it has changed
                dtCapturePrint();
                return;
            }

            iconPropertyList.clear();   // Redundant?
            iconPropertyList2x.clear(); // 184x88 only - see displayBitmap2x()

            bool textToPrint = false;

            switch (dtSystemState()) // Real state, or a DisplayTest.ino scenario
            {

                /*
                               111111111122222222223333333333444444444455555555556666
                     0123456789012345678901234567890123456789012345678901234567890123
                    .----------------------------------------------------------------
                   0|   *******         **             **         *****************
                   1|  *       *        **             **         *               *
                   2| *  *****  *       **          ******        * ***  ***  *** *
                   3|*  *     *  *      **         *      *       * ***  ***  *** ***
                   4|  *  ***  *        **       * * **** * *     * ***  ***  ***   *
                   5|    *   *       ** ** **    * * **** * *     * ***  ***  ***   *
                   6|      *          ******     * *      * *     * ***  ***  ***   *
                   7|     ***          ****      * *      * *     * ***  ***  ***   *
                   8|      *            **       * *      * *     * ***  ***  *** ***
                   9|                            * *      * *     * ***  ***  *** *
                  10|                              *      *       *               *
                  11|                               ******        *****************
                  12|
                  13|
                  14|
                  15|
                  16|
                  17|
                  18|       *
                  19|       *
                  20|    *******
                  21|   *   *   *               ***               ***      ***
                  22|  *    *    *             *   *             *   *    *   *
                  23|  *    *    *             *   *             *   *    *   *
                  24|  *    *    *     **       * *               * *      * *
                  25|******* *******   **        *                 *        *
                  26|  *    *    *              * *               * *      * *
                  27|  *    *    *             *   *             *   *    *   *
                  28|  *    *    *             *   *             *   *    *   *
                  29|   *   *   *      **      *   *     **      *   *    *   *
                  30|    *******       **       ***      **       ***      ***
                  31|       *
                  32|       *
                  33|
                  34|
                  35|
                  36|   **                                                  *******
                  37|   * *                    ***      ***                 *     **
                  38|   *  *   *              *   *    *   *                *      **
                  39|   *   * *               *   *    *   *                *       *
                  40|    *   *        **       * *      * *                 * ***** *
                  41|    *    *       **        *        *                  *       *
                  42|     *    *               * *      * *                 * ***** *
                  43|     **    *             *   *    *   *                *       *
                  44|     ****   *            *   *    *   *                * ***** *
                  45|     **  ****    **      *   *    *   *                *       *
                  46|     **          **       ***      ***                 *       *
                  47|   ******                                              *********
                */

            case (STATE_ROVER_NOT_STARTED):
                // displayHorizontalAccuracy(&iconPropertyList, &CrossHairProperties,
                //                           0b11111111); // Single crosshair, no blink
                // paintLogging(&iconPropertyList);
                // displaySivVsOpenShort(&iconPropertyList);
                // displayBatteryVsEthernet(&iconPropertyList);
                // displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 only
                // setRadioIcons(&iconPropertyList);
                // break;
            case (STATE_ROVER_CONFIG_WAIT):
                // displayHorizontalAccuracy(&iconPropertyList, &CrossHairProperties,
                //                           0b11111111); // Single crosshair, no blink
                // paintLogging(&iconPropertyList);
                // displaySivVsOpenShort(&iconPropertyList);
                // displayBatteryVsEthernet(&iconPropertyList);
                // displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 only
                // setRadioIcons(&iconPropertyList);
                if (present.display_type == DISPLAY_184x88)
                    paintConfiguring184x88("ROVER");
                else
                    displayRoverStart(0);
                break;
            case (STATE_ROVER_NO_FIX):
                displayHorizontalAccuracy(&iconPropertyList, &CrossHairProperties,
                                          0b01010101); // Single crosshair, blink
                paintLogging(&iconPropertyList);
                displaySivVsOpenShort(&iconPropertyList);
                displayTiltIcon(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList);
                displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                break;
            case (STATE_ROVER_FIX):

                //LG290P will be in Rover Fix while PPP is converging
                if(dtPppConverging() == true)
                    displayRTKAccuracy(&iconPropertyList, &CrossHairPppConvergedProperties, false); // Crosshair with P, blink
                else
                    displayHorizontalAccuracy(&iconPropertyList, &CrossHairProperties, 0b11111111); // Single crosshair, no blink
                    
                paintLogging(&iconPropertyList);
                displaySivVsOpenShort(&iconPropertyList);
                displayTiltIcon(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList);
                displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                break;
            case (STATE_ROVER_RTK_FLOAT):
                // displayHorizontalAccuracy(&iconPropertyList, &CrossHairDualProperties,
                //                           0b01010101); // Dual crosshair, blink
                
                //LG290P will be in RTK 'Float' once PPP is converged
                if(dtPppConverged() == true)
                    displayRTKAccuracy(&iconPropertyList, &CrossHairPppConvergedProperties, true); // Crosshair with P, no blink
                else if(dtPppConverging() == true)
                    displayRTKAccuracy(&iconPropertyList, &CrossHairPppConvergedProperties, false); // Crosshair with P, blink
                else
                    displayRTKAccuracy(&iconPropertyList, &CrossHairDualProperties, false); // Dual crosshair, blink

                paintLogging(&iconPropertyList);
                displaySivVsOpenShort(&iconPropertyList);
                displayTiltIcon(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList);
                displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                break;
            case (STATE_ROVER_RTK_FIX):
                // displayHorizontalAccuracy(&iconPropertyList, &CrossHairDualProperties,
                //                           0b11111111); // Dual crosshair, no blink
                displayRTKAccuracy(&iconPropertyList, &CrossHairDualProperties, true); // Dual crosshair, no blink
                paintLogging(&iconPropertyList);
                displaySivVsOpenShort(&iconPropertyList);
                displayTiltIcon(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList);
                displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                break;

            case (STATE_BASE_CASTER_NOT_STARTED):
            case (STATE_BASE_ASSIST_NOT_STARTED):
            case (STATE_BASE_NOT_STARTED):
            case (STATE_BASE_CONFIG_WAIT):
                if (present.display_type == DISPLAY_184x88)
                    paintConfiguring184x88(settings.baseCasterOverride ? "BASECAST" : "BASE");
                else
                    displayBaseStart(0); // Show 'Base' while the system configures the Base
                break;

            // Start of base / survey in / NTRIP mode
            // Screen is displayed while we are waiting for horz accuracy to drop to appropriate level
            // Blink crosshair icon until we have we have horz accuracy < user defined level
            case (STATE_BASE_TEMP_SETTLE):
                displayHorizontalAccuracy(&iconPropertyList, &CrossHairProperties,
                                          0b01010101); // Single crosshair, blink
                paintLogging(&iconPropertyList);
                displaySivVsOpenShort(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList);
                displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                break;
            case (STATE_BASE_TEMP_SURVEY_STARTED):
                paintLogging(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList); // Top right
                displayFullIPAddress(&iconPropertyList);     // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                paintBaseTempSurveyStarted(&iconPropertyList);
                displayBaseSiv(&iconPropertyList); // 128x64 / 184x88 only
                break;
            case (STATE_BASE_TEMP_TRANSMITTING): {
                paintLogging(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList); // Top right
                displayFullIPAddress(&iconPropertyList);     // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                // SIV before RTCM: on 184x88, paintRTCM()'s merged status line centers itself
                // against where the SIV text ends (rule 4) - it needs that x first.
                uint8_t sivEndX = displayBaseSiv(&iconPropertyList); // 128x64 / 184x88 only
                paintRTCM(&iconPropertyList, sivEndX);
            }
            break;
            case (STATE_BASE_FIXED_NOT_STARTED):
                if (present.display_type == DISPLAY_184x88)
                    paintConfiguring184x88(settings.baseCasterOverride ? "BASECAST" : "BASE"); // Same frame as configuring
                else
                    displayBaseSuccess(0); // Show 'Base Started' while the system configures the Base
                // displayBatteryVsEthernet(&iconPropertyList); // Top right
                // displayFullIPAddress(&iconPropertyList);     // Bottom left - 128x64 / 184x88 only
                // setRadioIcons(&iconPropertyList);
                break;
            case (STATE_BASE_FIXED_TRANSMITTING): {
                paintLogging(&iconPropertyList);
                displayBatteryVsEthernet(&iconPropertyList); // Top right
                displayFullIPAddress(&iconPropertyList);     // Bottom left - 128x64 / 184x88 only
                setRadioIcons(&iconPropertyList);
                // SIV before RTCM - see the STATE_BASE_TEMP_TRANSMITTING case above.
                uint8_t sivEndX = displayBaseSiv(&iconPropertyList); // 128x64 / 184x88 only
                paintRTCM(&iconPropertyList, sivEndX);
            }
            break;

            case (STATE_NTPSERVER_NOT_STARTED):
            case (STATE_NTPSERVER_NO_SYNC): {
                paintClock(&iconPropertyList, true); // Blink
                displaySivVsOpenShort(&iconPropertyList);

                iconPropertyBlinking prop;
                prop.icon = EthernetIconProperties.iconDisplay[present.display_type];
#ifdef COMPILE_ETHERNET
                if (networkInterfaceHasInternet(NETWORK_ETHERNET))
                    prop.duty = 0b11111111;
                else
#endif // COMPILE_ETHERNET
                    prop.duty = 0b01010101;
                iconPropertyList.push_back(prop);

                if (present.display_type == DISPLAY_64x48)
                    paintIPAddress(); // Top left
                else
                    displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 / 184x88 only
            }
            break;

            case (STATE_NTPSERVER_SYNC): {
                paintClock(&iconPropertyList, false); // No blink
                displaySivVsOpenShort(&iconPropertyList);
                paintLogging(&iconPropertyList, false, true); // No pulse, NTP

                iconPropertyBlinking prop;
                prop.icon = EthernetIconProperties.iconDisplay[present.display_type];
#ifdef COMPILE_ETHERNET
                if (networkInterfaceHasInternet(NETWORK_ETHERNET))
                    prop.duty = 0b11111111;
                else
#endif // COMPILE_ETHERNET
                    prop.duty = 0b01010101;
                iconPropertyList.push_back(prop);

                if (present.display_type == DISPLAY_64x48)
                    paintIPAddress(); // Top left
                else
                    displayFullIPAddress(&iconPropertyList); // Bottom left - 128x64 / 184x88 only
            }
            break;

            case (STATE_PROFILE):
                paintProfile(displayProfile);
                break;
            case (STATE_DISPLAY_SETUP):
                paintDisplaySetup();
                textToPrint = true;
                break;
            case (STATE_WEB_CONFIG_NOT_STARTED):
                displayWebConfigNotStarted(); // Display 'Web Config'
                break;
            case (STATE_WEB_CONFIG):
                displayWebConfig(iconPropertyList); // Display IP, subnet mask, etc.
                textToPrint = true;
                break;

            case (STATE_KEYS_REQUESTED):
                // Do nothing. Quick, fall through state.
                break;

            case (STATE_ESPNOW_PAIRING_NOT_STARTED):
                paintEspNowPairing();
                break;
            case (STATE_ESPNOW_PAIRING):
                paintEspNowPairing();
                break;

            case (STATE_SHUTDOWN):
                displayShutdown();
                break;
            default:
                systemPrintf("Unknown display: %d\r\n", systemState);
                displayError("Display");
                break;
            }

            // Now add the icons
            static uint8_t blinkState = 0b10000000;
            blinkState <<= 1;
            if (blinkState == 0)
                blinkState = 0b00000001;
            if (present.display_type == DISPLAY_184x88)
                blinkState = 0b11111111; // No blinking on e-paper: any icon with a non-zero duty is drawn steady
            if ((iconPropertyList.begin() != iconPropertyList.end()) || (iconPropertyList2x.begin() != iconPropertyList2x.end()) || textToPrint) // Check there is something to display
            {
                for (auto it = iconPropertyList.begin(); it != iconPropertyList.end(); it = std::next(it))
                {
                    if ((it->duty & blinkState) > 0)
                        displayBitmap(it->icon.xPos, it->icon.yPos, it->icon.width, it->icon.height,
                                    (const uint8_t *)it->icon.bitmap);
                }

                for (auto it = iconPropertyList2x.begin(); it != iconPropertyList2x.end(); it = std::next(it))
                {
                    if ((it->duty & blinkState) > 0)
                        displayBitmap2x(it->icon.xPos, it->icon.yPos, (const uint8_t *)it->icon.bitmap,
                                        it->icon.width, it->icon.height);
                }

                if (dtActive() && (dtScenario()->screen == DT_SCREEN_BORDER))
                    drawFrame(); // DisplayTest.ino: mark the panel's outermost pixels

                dtInvertFrame(); // DisplayTest.ino INVERT experiment
                theDisplay->displayRegular(); // Push internal buffer to display
            }
        }
        else
        {
            // It is not yet time to update the display
            // Check busy and put the display into deepSleep if needed
            // OLED isBusy will always return false
            // OLED deepSleep does nothing
            // e-paper isBusy will return true when the SSD168x is busy or is in deep sleep
            // e-paper isBusy includes a timer to prevent it pounding the I2C bus
            if (theDisplay->isBusy())
                ; // Do nothing
            else
                theDisplay->deepSleep();
        }
    } // End display online
}

void displaySplash()
{
    // Assemble device name etc. using the best available information
    assembleDeviceName();

    if (settings.detectedGnssReceiver == GNSS_RECEIVER_UNKNOWN)
    {
        displaySplashCommon(false); // Full product name not known
    }
    else
    {
        displaySplashCommon(true); // Full product name known
    }
}
void displaySplashNameKnown()
{
    displaySplashCommon(true); // Full product name known
}
void displaySplashCommon(bool nameKnown)
{
    if (online.display == true)
    {
        // e-paper: beginDisplay() already shows STARTING - no splash to wait for or redraw
        if (present.display_type == DISPLAY_184x88)
            return;

        // Shorten logo display if locally compiled
        if (ENABLE_DEVELOPER == false)
        {
            // Finish displaying the logo
            while ((millis() - splashStart) < minSplashFor)
                delay(10);
        }

        theDisplay->erase();

        if (present.display_type == DISPLAY_184x88)
        {
            paintBootInfo184x88(nameKnown ? displayName : productVariantProperties->name);
            theDisplay->displaySplash();
            if (!nameKnown)
                splashStart = millis();
            return;
        }

        int fontHeight = 8;
        int numLines = productVariantProperties->rtkPrefix ? 4 : 3;
        int yPos = (theDisplay->getHeight() - ((fontHeight * 4) + 2 + 5 + 7)) / 2;

        // Display the product name
        printTextCenter(getBrandAttributeFromProductVariant(productVariant)->name,
                            yPos, QW_FONT_5X7, QW_EP_FONT_5X7, 1, false); // text, y, font type, kerning, inverted

        if (productVariantProperties->rtkPrefix)
        {
            yPos = yPos + fontHeight + 2;
            printTextCenter("RTK", yPos, QW_FONT_8X16, QW_EP_FONT_8X16, 1, false);
        }

        yPos = yPos + fontHeight + 5;
        printTextCenter(nameKnown ? displayName : productVariantProperties->name,
                        yPos, QW_FONT_8X16, QW_EP_FONT_8X16, 1, false);

        yPos = yPos + fontHeight + 7;
        char unitFirmware[50];
        espFirmwareVersionGet(unitFirmware, sizeof(unitFirmware), false);
        printTextCenter(unitFirmware, yPos, QW_FONT_5X7, QW_EP_FONT_5X7, 1, false);

        theDisplay->displaySplash();

        // Restart the timer for the splash screen display
        if (!nameKnown)
            splashStart = millis();
    }
}

// 184x88 boot logo: the powered-off screen's 170x24 SparkPNT logo, alone, centered on the panel
void paintBootLogo184x88()
{
    displayBitmap((theDisplay->getWidth() - SparkPNT_PoweredOff_Logo_Width) / 2,
                  (theDisplay->getHeight() - SparkPNT_PoweredOff_Logo_Height) / 2, SparkPNT_PoweredOff_Logo_Width,
                  SparkPNT_PoweredOff_Logo_Height, SparkPNT_PoweredOff_Logo);
}

// 184x88 boot screen: the SparkPNT logo, model and firmware version as three centered lines.
// Logo in rows 3-26, then the model and firmware version in 10x20, each in a 20 px band
// (rows 34-53 and 60-79), leaving 6-8 px gaps between the lines.
void paintBootInfo184x88(const char *model)
{
    // Logo (the one generated from the SparkPNT SVG), rows 3-26
    displayBitmap((theDisplay->getWidth() - SparkPNT_PoweredOff_Logo_Width) / 2, 3, SparkPNT_PoweredOff_Logo_Width,
                  SparkPNT_PoweredOff_Logo_Height, SparkPNT_PoweredOff_Logo);

    // Model - 10x20 (rows 34-53), else 8x16 centered in the same band
    theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20);
    if (printedTextWidth(model) <= theDisplay->getWidth())
        printTextCenter(model, 34, QW_FONT_8X16, QW_EP_FONT_10X20, 1, false);
    else
        printTextCenter(model, 36, QW_FONT_8X16, QW_EP_FONT_8X16, 1, false);

    // Firmware version - 10x20 (rows 60-79), else 10x20 without kerning (fits 18 characters,
    // ie: "v3.10-Sep 29 2026"), else 8x16, else 5x7, centered in the same band
    char unitFirmware[50];
    espFirmwareVersionGet(unitFirmware, sizeof(unitFirmware), false);
    theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20);
    if (printedTextWidth(unitFirmware) <= theDisplay->getWidth())
        printTextCenter(unitFirmware, 60, QW_FONT_8X16, QW_EP_FONT_10X20, 1, false);
    else if (theDisplay->getStringWidth(unitFirmware) <= theDisplay->getWidth())
        printTextCenter(unitFirmware, 60, QW_FONT_8X16, QW_EP_FONT_10X20, 0, false);
    else
    {
        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16);
        if (printedTextWidth(unitFirmware) <= theDisplay->getWidth())
            printTextCenter(unitFirmware, 62, QW_FONT_8X16, QW_EP_FONT_8X16, 1, false);
        else
            printTextCenter(unitFirmware, 66, QW_FONT_5X7, QW_EP_FONT_5X7, 1, false);
    }
}

void displayShutdown()
{
    displayMessage("Shutting Down...", 0);
}

// Draw the SparkPNT logo and model name, then hand off to displayNothing() to push it to the
// panel. E-paper is bistable - whatever is drawn here stays visible with zero power while the
// unit is off, unlike displayShutdown()'s "Shutting Down..." message which only shows briefly
// before power is actually cut. 184x88 e-paper only: the OLEDs have no meaningful "powered off"
// image and this would just waste a partial-update cycle on them.
void displayPoweredOff()
{
    if (present.display_type != DISPLAY_184x88)
        return;
    if (online.display == false)
        return;

    theDisplay->erase();
    paintPoweredOff184x88();
    theDisplay->displayNothing();
}

// 184x88 power screens: the SparkPNT logo (rows 3-26), a status word in Terminus Bold 20
// (rows 36-50) and a detail line (rows 62-74) in Terminus Bold 20, or 8x16 if it doesn't fit.
// The powered-off image stays on the panel, and boot draws the same layout with STARTING - only
// the words change between the two.
void paintPowerScreen184x88(const char *word, const char *detail)
{
    uint8_t width = theDisplay->getWidth();
    displayBitmap((width - SparkPNT_PoweredOff_Logo_Width) / 2, 3, SparkPNT_PoweredOff_Logo_Width,
                  SparkPNT_PoweredOff_Logo_Height, SparkPNT_PoweredOff_Logo);

    uint8_t wordWidth = stripTextWidth(&stripText20, word);
    printStripText((wordWidth < width) ? (width - wordWidth) / 2 : 0, 36, &stripText20, word, false);

    uint8_t detailWidth = epTextWidth(&epFontText20, detail) - 1; // Less the space after the last letter
    if (detailWidth <= width)
        epPrint((width - detailWidth) / 2, 75, &epFontText20, detail);
    else
        printTextCenter(detail, 62, QW_FONT_8X16, QW_EP_FONT_8X16, 1, false);
}

// Logo, STARTING and the firmware version - shown from the first image after power on until the
// first mode starts configuring
void paintStarting184x88()
{
    char unitFirmware[50];
    espFirmwareVersionGet(unitFirmware, sizeof(unitFirmware), false);
    paintPowerScreen184x88("STARTING", unitFirmware);
}

// Logo, the mode (ROVER, BASE or BASECAST) and "Configuring" - the one screen shown while the GNSS is
// configured for that mode. The status screen replaces it directly, with no "Started" message.
// Both lines are Terminus Bold 32: capitals on rows 32-51 and 59-78, the descenders of "Configuring"
// down to row 83.
void paintConfiguring184x88(const char *mode)
{
    uint8_t width = theDisplay->getWidth();
    displayBitmap((width - SparkPNT_PoweredOff_Logo_Width) / 2, 3, SparkPNT_PoweredOff_Logo_Width,
                  SparkPNT_PoweredOff_Logo_Height, SparkPNT_PoweredOff_Logo);

    const char *lines[] = {mode, "Configuring"};
    const uint8_t baselines[] = {52, 79};
    for (int i = 0; i < 2; i++)
    {
        uint8_t lineWidth = epTextWidth(&epFontText32, lines[i]) - 1; // Less the space after the last letter
        epPrint((lineWidth < width) ? (width - lineWidth) / 2 : 0, baselines[i], &epFontText32, lines[i]);
    }
    theDisplay->displaySplash(); // Partial update; an unchanged frame is not pushed
}

// Why the unit turned off, shown on the 184x88 off screen: POWERED OFF, CHARGE BATTERY or AUTO OFF
const char *powerOffWord = "POWERED OFF";

// Logo, powerOffWord, the model and the 6 character Bluetooth ID
void paintPoweredOff184x88()
{
    char detail[40];
    snprintf(detail, sizeof(detail), "%s  %s", displayName, serialNumber);
    paintPowerScreen184x88(powerOffWord, detail);
}

// Displays a small error message then hard freeze
// Text wraps and is small but legible
void displayError(const char *errorMessage)
{
    if (online.display == true)
    {
        theDisplay->erase(); // Clear the display's internal buffer

        theDisplay->setCursor(0, 0);      // x, y
        theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7); // Set font to smallest
        theDisplay->print("Error:");

        theDisplay->setCursor(2, 10);
        // theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16);
        theDisplay->print(errorMessage);

        theDisplay->displayMessage(); // Push internal buffer to display

        while (1)
            delay(10); // Hard freeze
    }
}

/*
               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
   0|                                             *****************
   1|                                             *               *
   2|                                             * ***  ***  *** *
   3|                                             * ***  ***  *** ***
   4|                                             * ***  ***  ***   *
   5|                                             * ***  ***  ***   *
   6|                                             * ***  ***  ***   *
   7|                                             * ***  ***  ***   *
   8|                                             * ***  ***  *** ***
   9|                                             * ***  ***  *** *
  10|                                             *               *
  11|                                             *****************
*/

// Print the classic battery icon with levels
void paintBatteryLevel(std::vector<iconPropertyBlinking> *iconList)
{
    if (online.display == true)
    {
        // Current battery charge level
        int batteryFraction = dtBatteryPercent() / 25;
        if (batteryFraction >= BATTERY_CHARGE_STATES)
            batteryFraction = BATTERY_CHARGE_STATES - 1;
        if (batteryFraction < 0)
            batteryFraction = 0;

        iconPropertyBlinking prop;
        prop.icon = BatteryProperties.iconDisplay[batteryFraction][present.display_type];
        prop.duty = (batteryFraction == 0) ? 0b01010101 : 0b11111111;

        if (present.display_type == DISPLAY_184x88)
        {
            // Fixed, right-anchored at 2x - the one top-row element that isn't part of the
            // dynamic pack in setRadioIcons() (rule 1).
            prop.icon.xPos = theDisplay->getWidth() - (2 * prop.icon.width);
            pushIcon2x(prop);
        }
        else
            iconList->push_back(prop);
    }
}

/*

  On 64x48:

               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
   0|
   1|
   2|
   3| ***   ***   ***   ***
   4|*   * *   * *   * *   *
   5|*   * *   * *   * *   *
   6| ***   ***   ***   ***
   7|*   * *   * *   * *   *
   8|*   * *   * *   * *   *
   9| ***   ***   ***   ***
  10|
  11|

  or

               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
   0|       *
   1|       **
   2|       ***
   3|    *  * **
   4|    ** * **
   5|     *****
   6|      ***
   7|      ***
   8|     *****
   9|    ** * **
  10|    *  * **
  11|       ***
  12|       **
  13|       *

  or

               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
   0|   *******         **
   1|  *       *        **
   2| *  *****  *       **
   3|*  *     *  *      **
   4|  *  ***  *        **
   5|    *   *       ** ** **
   6|      *          ******
   7|     ***          ****
   8|      *            **


  On 128x64:

               111111111122222222223333333333444444444455555555556666666666777777777788888888889999999999AAAAAAAAAABBBBBBBBBBCCCCCCCC
     01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567
    .--------------------------------------------------------------------------------------------------------------------------------
     |-----4 digit MAC-----|  |--BT-|  |---WiFi----|  |--Cellular-|  |--ESP-|  |-Down-| |--Up--| |-Dynamic/Base|  |--Battery / ETH--|


            *                                                                                                          ***         
         *******                                                        **   *                                        ****         
        *   *   *                                                       * * *                                        ****          
       *    *    *                                                      *  *   *                                    ****           
       *    *    *                                                      *   * *                                     *** *          
       *    *    *                                                       *   *   *                                  **   *         
     ******* ******* |----- Horiz Acc (5 chars) (8x16) -----|            *    * *    |---- SIV (3 chars) ---|             *        
       *    *    *                                                        *    *                                           *       
       *    *    *                                                        **    *                                           *      
       *    *    *                                                        ****   *                                         * *     
        *   *   *                                                         **  ****                                      **    *    
         *******                                                          **                                           *       *   
            *                                                           ******                                         *        *  
            *                                                                                                         *          * 
                                                                                                                    ***************

     |------------------------------------------ IP ------------------------------------------|      |-Corr Source-|       |Logging|

  On 184x88:

               111111111122222222223333333333444444444455555555556666666666777777777788888888889999999999AAAAAAAAAABBBBBBBBBBCCCCCCCCCCDDDDDDDDDDEEEEEEEEEEFFFFFFFFFFHHHHHHHHHHIIIIIIIIIIJJJJ
     0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
    .--------------------------------------------------------------------------------------------------------------------------------
     |-------------------- 6 digit MAC (10x20) -----------------|    |--BT-|    |---WiFi----|    |--Cellular-|    |--ESP-|    |-Down-|   |--Up--|   |-Dynamic/Base|      |--Battery / ETH--|


            *                                                                                                                                                                    ***         
         *******                                                                                     **   *                                                                     ****         
        *   *   *                                                                                    * * *                                                                     ****          
       *    *    *                                                                                   *  *   *                                                                 ****           
       *    *    *                                                                                   *   * *                                                                  *** *          
       *    *    *                                                                                    *   *   *                                                               **   *         
     ******* ******* |---------- Horiz Acc (5 chars) (10x20) ---------|                               *    * *    |--- SIV (3 chars) (10x20) ---|                                   *        
       *    *    *                                                                                     *    *                                                                        *       
       *    *    *                                                                                     **    *                                                                        *      
       *    *    *                                                                                     ****   *                                                                      * *     
        *   *   *                                                                                      **  ****                                                                   **    *    
         *******                                                                                       **                                                                        *       *   
            *                                                                                        ******                                                                      *        *  
            *                                                                                                                                                                   *          * 
                                                                                                                                                                              ***************


     |----------------------------------------------------------------- IP (15 chars) (10x20) -------------------------------------------------------------|    |-Corr Source-|    |Logging|

*/

// Total pixel width needed to show every currently active base broadcast icon, gaps included.
// Used both to size the icon zone and to know how much room is left for the IP address text.
uint16_t baseBroadcastIconsTotalWidth()
{
    if (!dtInBaseMode())
        return 0;

    static const BCAST_ID_T priority[BCAST_NUM] = {BCAST_ESPNOW, BCAST_RADIO_LORA, BCAST_NTRIP_SERVER,
                                                    BCAST_NTRIP_CASTER};
    const uint8_t iconGap = 2;
    // 184x88 draws these icons at 2x (displayBitmap2x()); 64x48/128x64 stay native.
    uint8_t scale = (present.display_type == DISPLAY_184x88) ? 2 : 1;

    uint16_t width = 0;
    for (uint8_t i = 0; i < BCAST_NUM; i++)
        if (dtBroadcastIsActive(priority[i]))
            width += (scale * broadcastIconAttributes[priority[i]].width) + iconGap;
    return width;
}

// Total pixel width needed to show the rover's correction-source icon, if any. Mirrors
// baseBroadcastIconsTotalWidth() above so displayFullIPAddress() can reserve room for whichever
// of the two (rover correction icon or base broadcast icons) actually applies - only one is ever
// non-zero at a time, since a display is either in rover or base mode.
uint16_t correctionIconTotalWidth()
{
    if (!dtInRoverMode())
        return 0;

    CORRECTION_ID_T correctionSource = dtCorrectionSource();
    if (correctionSource >= CORR_NUM)
        return 0;

    const uint8_t iconGap = 2;
    uint8_t scale = (present.display_type == DISPLAY_184x88) ? 2 : 1;
    return (scale * correctionIconAttributes[correctionSource].width) + iconGap;
}

// Show which method(s) are currently being used to broadcast corrections out (Base mode only)
// Icons pack right-to-left, using each icon's real width (not a fixed nominal box) plus a small
// gap, so multiple active icons fit in the tight zone available. If there isn't enough
// horizontal room, the lowest priority icons are dropped. Draws at 2x on 184x88.
void paintBaseBroadcastIcons(std::vector<iconPropertyBlinking> *iconList, uint8_t zoneRightEdge,
                              uint8_t zoneLeftEdge, uint8_t rowBottomEdge)
{
    iconPropertyBlinking prop;
    prop.duty = 0b11111111;

    // Priority order - most locally relevant (ESP-NOW) is placed closest to the Logging icon
    static const BCAST_ID_T priority[BCAST_NUM] = {BCAST_ESPNOW, BCAST_RADIO_LORA, BCAST_NTRIP_SERVER,
                                                    BCAST_NTRIP_CASTER};

    const uint8_t iconGap = 2; // Buffer between the Logging icon and stacked icons, and between each other
    uint8_t scale = (present.display_type == DISPLAY_184x88) ? 2 : 1;

    uint8_t cellRight = zoneRightEdge;
    for (uint8_t i = 0; i < BCAST_NUM; i++)
    {
        BCAST_ID_T id = priority[i];
        if (!dtBroadcastIsActive(id))
            continue;

        const correctionIconAttribute *attr = &broadcastIconAttributes[id];

        int16_t cellLeft = (int16_t)cellRight - (scale * attr->width) - iconGap;
        if (cellLeft < zoneLeftEdge)
            break; // Out of horizontal room - drop the remaining (lower priority) icons

        prop.icon.bitmap = attr->pointer;
        prop.icon.width = attr->width;
        prop.icon.height = attr->height;
        prop.icon.xPos = cellLeft;
        prop.icon.yPos = rowBottomEdge - (scale * attr->height);
        if (scale == 2)
            pushIcon2x(prop);
        else
            iconList->push_back(prop);

        cellRight = cellLeft; // Next icon goes immediately to the left, minus the gap
    }
}

// Turn on various icons in the Radio area
// ie: Bluetooth, WiFi, ESP Now, Mode indicators, as well as sub states of each (MAC, Blinking, Arrows, etc), depending
// on connection state This function has all the logic to determine how a shared icon spot should act. ie: if we need an
// up arrow, blink the ESP Now icon, etc.
void setRadioIcons(std::vector<iconPropertyBlinking> *iconList)
{
    iconPropertyBlinking prop;

    if (online.display == true)
    {
        if (present.display_type == DISPLAY_64x48)
        {
            // There are three spots for icons in the Wireless area, left/center/right
            // There are three radios that could be active: Bluetooth (always indicated), WiFi (if enabled), ESP-NOW (if
            // enabled) Because of lack of space we will indicate the Base/Rover if only two radios or less are active
            //
            // Top left corner - Radio icon indicators take three spots (left/center/right)
            // Allowed icon combinations:
            // Bluetooth + Rover/Base
            // WiFi + Bluetooth + Rover/Base
            // ESP-NOW + Bluetooth + Rover/Base
            // ESP-NOW + Bluetooth + WiFi

            // Count the number of radios in use
            uint8_t numberOfRadios = 1; // Bluetooth always indicated.
            if (wifiStationRunning || wifiSoftApRunning)
                numberOfRadios++;
            if (wifiEspNowRunning)
                numberOfRadios++;

            // Bluetooth only
            if (numberOfRadios == 1)
            {
                setBluetoothIcon_OneRadio(iconList);
                setModeIcon(iconList); // Turn on Rover/Base type icons
            }

            else if (numberOfRadios == 2)
            {
                setBluetoothIcon_TwoRadios(iconList);

                // Do we have WiFi or ESP
                if (wifiStationRunning || wifiSoftApRunning)
                    setWiFiIcon_TwoRadios(iconList);
                else if (wifiEspNowRunning)
                    setESPNowIcon_TwoRadios(iconList);

                setModeIcon(iconList); // Turn on Rover/Base type icons
            }

            else if (numberOfRadios == 3)
            {
                // Bluetooth is center
                setBluetoothIcon_TwoRadios(iconList);

                // ESP Now is left
                setESPNowIcon_TwoRadios(iconList);

                // WiFi is right
                setWiFiIcon_ThreeRadios(iconList);

                // No Rover/Base icons
            }

            // On 64x48: squeeze the icon between SIV and logging
            static bool correctionsIconPosCalculated = false;
            const uint8_t correctionsIconXPos = 39;
            static uint8_t correctionsIconYPos = 48;
            // Calculate the highest (lowest!) Y position for the corrections icon
            // Do it only once...
            if (!correctionsIconPosCalculated)
            {
                for (int i = 0; i < CORR_NUM; i++)
                    if ((48 - (correctionIconAttributes[i].yOffset + correctionIconAttributes[i].height)) <
                        correctionsIconYPos)
                        correctionsIconYPos =
                            48 - (correctionIconAttributes[i].yOffset + correctionIconAttributes[i].height);
                correctionsIconPosCalculated = true;
            }

            if (inRoverMode() == true)
            {
                CORRECTION_ID_T correctionSource = correctionGetSource();
                if (correctionSource < CORR_NUM)
                {
                    prop.duty = 0b11111111;
                    prop.icon.bitmap = correctionIconAttributes[correctionSource].pointer;
                    prop.icon.width = correctionIconAttributes[correctionSource].width;
                    prop.icon.height = correctionIconAttributes[correctionSource].height;
                    prop.icon.xPos = correctionsIconXPos + correctionIconAttributes[correctionSource].xOffset;
                    prop.icon.yPos = correctionsIconYPos + correctionIconAttributes[correctionSource].yOffset;
                    iconList->push_back(prop);
                }
            }
            else if (inBaseMode() == true)
            {
                // The RTCM label moved up under Xmitting, so the bottom row now fits two icons.
                // x 0-27 is left for the left justified RTCM count.
                const uint8_t broadcastIconsXPos = 28;
                paintBaseBroadcastIcons(iconList, LoggingIconXPos64x48, broadcastIconsXPos, 48);
            }
        }
        else if (present.display_type == DISPLAY_128x64)
        {
            paintMACAddress4digit(0, 3); // Columns 0 to 22

            // Bluetooth indicated when connected: Columns 25 to 31 . TODO don't count if BT radio type is OFF.
            if (bluetoothGetState() == BT_CONNECTED)
            {
                prop.duty = 0b11111111;
                prop.icon = BTSymbol128x64;
                iconList->push_back(prop);
            }

            // WiFi : Columns 34 - 46
            if (wifiStationRunning && networkInterfaceHasInternet(NETWORK_WIFI_STATION))
            {
                // Display solid icon based on RSSI
                displayWiFiIcon(iconList, prop, ICON_POSITION_CENTER, 0b11111111);
            }
            else if (wifiStationRunning && (networkInterfaceHasInternet(NETWORK_WIFI_STATION) == false))
            {
                // We are not connected: animate while connecting, otherwise blink
                displayWiFiNotOnlineIcon(iconList, prop, ICON_POSITION_CENTER, 0b01010101);
            }
            else if (wifiSoftApRunning)
            {
                // We are in AP mode, solid WiFi icon
                displayWiFiIcon(iconList, prop, ICON_POSITION_CENTER, 0b11111111);
            }

#ifdef COMPILE_CELLULAR
            // Cellular : Columns 49 - 61
            // From the LARA_R6 AT Command Reference AT+CSQ, RSSI can be 0-31:
            // 0 RSSI of the network <= -113 dBm
            // 1 -111 dBm
            // 2...30 -109 dBm <= RSSI of the network <= -53 dBm
            // 31 -51 dBm <= RSSI of the network
            if (cellularIsAttached)
            {
                prop.duty = 0b11111111;
                prop.icon.bitmap = nullptr;
                // Based on RSSI, select icon
                if (cellularRSSI >= 31)
                    prop.icon = CellularSymbol3128x64;
                else if (cellularRSSI >= 2)
                    prop.icon = CellularSymbol2128x64;
                else if (cellularRSSI >= 1)
                    prop.icon = CellularSymbol1128x64;
                else
                    prop.icon = CellularSymbol0128x64;
                if (prop.icon.bitmap != nullptr)
                    iconList->push_back(prop);
            }
#endif // /COMPILE_CELLULAR

            if (espNowIsPaired()) // ESPNOW : Columns 64 - 71
            {
                iconPropertyBlinking prop;
                prop.duty = 0b11111111;
                prop.icon.bitmap = nullptr;
                // Based on RSSI, select icon
                if (espNowRSSI >= -40)
                    prop.icon = ESPNowSymbol3128x64;
                else if (espNowRSSI >= -60)
                    prop.icon = ESPNowSymbol2128x64;
                else if (espNowRSSI >= -80)
                    prop.icon = ESPNowSymbol1128x64;
                else if (espNowRSSI > -255)
                    prop.icon = ESPNowSymbol0128x64;
                // Don't display a symbol if RSSI == -255
                if (prop.icon.bitmap != nullptr)
                    iconList->push_back(prop);
            }

            if (bluetoothGetState() == BT_CONNECTED)
            {
                if (bluetoothIncomingRTCM == true) // Download : Columns 74 - 81
                {
                    prop.icon = DownloadArrow128x64;
                    prop.duty = 0b11111111;
                    iconList->push_back(prop);
                    bluetoothIncomingRTCM = false;
                }
                if (bluetoothOutgoingRTCM == true) // Upload : Columns 83 - 90
                {
                    prop.icon = UploadArrow128x64;
                    prop.duty = 0b11111111;
                    iconList->push_back(prop);
                    bluetoothOutgoingRTCM = false;
                }
            }

            if (espNowIsPaired())
            {
                if (espNowIncomingRTCM == true) // Download : Columns 74 - 81
                {
                    prop.icon = DownloadArrow128x64;
                    prop.duty = 0b11111111;
                    iconList->push_back(prop);
                    espNowIncomingRTCM = false;
                }
                if (espNowOutgoingRTCM == true) // Upload : Columns 83 - 90
                {
                    prop.icon = UploadArrow128x64;
                    prop.duty = 0b11111111;
                    iconList->push_back(prop);
                    espNowOutgoingRTCM = false;
                }
            }

            if (usbSerialIncomingRtcm)
            {
                // Download : Columns 74 - 81
                prop.icon = DownloadArrow128x64;
                prop.duty = 0b11111111;
                iconList->push_back(prop);
                usbSerialIncomingRtcm = false;
            }

            if (gnssExternalIncomingRtcm)
            {
                // Download : Columns 74 - 81
                prop.icon = DownloadArrow128x64;
                prop.duty = 0b11111111;
                iconList->push_back(prop);
                gnssExternalIncomingRtcm = false;
            }

            bool networkHasInternet = false;

#ifdef COMPILE_ETHERNET
            if (networkInterfaceHasInternet(NETWORK_ETHERNET))
                networkHasInternet = true;
#endif // COMPILE_ETHERNET

#ifdef COMPILE_WIFI
            if (networkInterfaceHasInternet(NETWORK_WIFI_STATION))
                networkHasInternet = true;
#endif // COMPILE_WIFI

#ifdef COMPILE_CELLULAR
            if (networkInterfaceHasInternet(NETWORK_CELLULAR))
                networkHasInternet = true;
#endif // COMPILE_CELLULAR

            if (networkHasInternet)
            {
                if (netIncomingRTCM == true) // Download : Columns 74 - 81
                {
                    prop.icon = DownloadArrow128x64;
                    prop.duty = 0b11111111;
                    iconList->push_back(prop);
                    netIncomingRTCM = false;
                }
                if (netOutgoingRTCM == true) // Upload : Columns 83 - 90
                {
                    prop.icon = UploadArrow128x64;
                    prop.duty = 0b11111111;
                    iconList->push_back(prop);
                    netOutgoingRTCM = false;
                }
            }

            switch (systemState) // Dynamic Model / Base : Columns 92 - 106
            {
            case (STATE_ROVER_NO_FIX):
            case (STATE_ROVER_FIX):
            case (STATE_ROVER_RTK_FLOAT):
            case (STATE_ROVER_RTK_FIX):
                paintDynamicModel(iconList, -1);
                break;
            case (STATE_BASE_TEMP_SETTLE):
            case (STATE_BASE_TEMP_SURVEY_STARTED): {
                prop.duty = 0b00001111;
                prop.icon = BaseTemporaryProperties.iconDisplay[present.display_type];
                iconList->push_back(prop);
            }
            break;
            case (STATE_BASE_TEMP_TRANSMITTING): {
                prop.duty = 0b11111111;
                prop.icon = BaseTemporaryProperties.iconDisplay[present.display_type];
                iconList->push_back(prop);
            }
            break;
            case (STATE_BASE_FIXED_TRANSMITTING): {
                prop.duty = 0b11111111;
                prop.icon = BaseFixedProperties.iconDisplay[present.display_type];
                iconList->push_back(prop);
            }
            break;
            default:
                break;
            }

            // On 128x64: put the corrections source icon on the bottom, hugging the Logging icon
            static bool correctionsIconPosCalculated = false;
            static uint8_t correctionsIconYPos = 64;
            // Calculate the highest (lowest!) Y position for the corrections icon
            // Do it only once...
            if (!correctionsIconPosCalculated)
            {
                for (int i = 0; i < CORR_NUM; i++)
                    if ((64 - (correctionIconAttributes[i].yOffset + correctionIconAttributes[i].height)) <
                        correctionsIconYPos)
                        correctionsIconYPos =
                            64 - (correctionIconAttributes[i].yOffset + correctionIconAttributes[i].height);
                correctionsIconPosCalculated = true;
            }

            if (inRoverMode() == true)
            {
                CORRECTION_ID_T correctionSource = correctionGetSource();
                if (correctionSource < CORR_NUM)
                {
                    // Gap is measured from the icon's real pixels, not its nominal cell, so narrow
                    // icons sit the same distance from the Logging icon as wide ones
                    const uint8_t iconGap = 2;
                    prop.duty = 0b11111111;
                    prop.icon.bitmap = correctionIconAttributes[correctionSource].pointer;
                    prop.icon.width = correctionIconAttributes[correctionSource].width;
                    prop.icon.height = correctionIconAttributes[correctionSource].height;
                    prop.icon.xPos = LoggingIconXPos128x64 - iconGap - correctionIconAttributes[correctionSource].width;
                    prop.icon.yPos = correctionsIconYPos + correctionIconAttributes[correctionSource].yOffset;
                    iconList->push_back(prop);
                }
            }
            else if (inBaseMode() == true)
            {
                // Size the icon zone exactly to fit every active broadcast icon so none are dropped
                uint8_t zoneLeftEdge = LoggingIconXPos128x64 - baseBroadcastIconsTotalWidth();
                paintBaseBroadcastIcons(iconList, LoggingIconXPos128x64, zoneLeftEdge, 64);
            }
        }
        else if (present.display_type == DISPLAY_184x88)
        {
            // Top row: every icon here draws at 2x (see displayBitmap2x()) and is packed left to
            // right immediately after whatever's to its left, reserving space only for icons that
            // are actually active (epaper_update.md Section 9/11, rule 1) - replacing the old fixed
            // per-icon columns, which assumed one specific combination of active icons and broke
            // (silently overlapped) whenever a different combination showed up. Only Battery stays
            // fixed, anchored to the right edge.
            const uint8_t iconGap = 4; // gap between packed icons, at 2x

            // The icons are queued at provisional x positions (one per slot), then re-packed by
            // their inked columns once the serial number's width is known - see the end of the
            // pack (rule 2)
            const size_t firstPackedIcon = iconPropertyList2x.size();
            uint8_t packX = 0;

            // Bluetooth indicated when connected. TODO don't count if BT radio type is OFF.
            if (dtBtConnected())
            {
                prop.duty = 0b11111111;
                prop.icon = BTSymbol184x88;
                prop.icon.xPos = packX;
                pushIcon2x(prop);
                packX += (2 * prop.icon.width) + iconGap;
            }

            // WiFi
            if (dtWifiStationRunning() && dtWifiStationInternet())
            {
                // Display solid icon based on RSSI
                displayWiFiIcon(iconList, prop, ICON_POSITION_184x88, 0b11111111);
                iconPropertyList2x.back().icon.xPos = packX;
                packX += (2 * iconPropertyList2x.back().icon.width) + iconGap;
            }
            else if (dtWifiStationRunning() && (dtWifiStationInternet() == false))
            {
                // We are not connected, no blink on e-paper
                displayWiFiNotConnectedIcon(iconList, prop, ICON_POSITION_184x88, 0b11111111);
                iconPropertyList2x.back().icon.xPos = packX;
                packX += (2 * iconPropertyList2x.back().icon.width) + iconGap;
            }
            else if (dtWifiSoftApRunning())
            {
                // We are in AP mode, solid WiFi icon
                displayWiFiIcon(iconList, prop, ICON_POSITION_184x88, 0b11111111);
                iconPropertyList2x.back().icon.xPos = packX;
                packX += (2 * iconPropertyList2x.back().icon.width) + iconGap;
            }

#ifdef COMPILE_CELLULAR
            // From the LARA_R6 AT Command Reference AT+CSQ, RSSI can be 0-31:
            // 0 RSSI of the network <= -113 dBm
            // 1 -111 dBm
            // 2...30 -109 dBm <= RSSI of the network <= -53 dBm
            // 31 -51 dBm <= RSSI of the network
            if (cellularIsAttached)
            {
                prop.duty = 0b11111111;
                prop.icon.bitmap = nullptr;
                // Based on RSSI, select icon
                if (cellularRSSI >= 31)
                    prop.icon = CellularSymbol3184x88;
                else if (cellularRSSI >= 2)
                    prop.icon = CellularSymbol2184x88;
                else if (cellularRSSI >= 1)
                    prop.icon = CellularSymbol1184x88;
                else
                    prop.icon = CellularSymbol0184x88;
                if (prop.icon.bitmap != nullptr)
                {
                    prop.icon.xPos = packX;
                    pushIcon2x(prop);
                    packX += (2 * prop.icon.width) + iconGap;
                }
            }
#endif // /COMPILE_CELLULAR

            if (dtEspNowPaired()) // ESPNOW
            {
                iconPropertyBlinking prop;
                prop.duty = 0b11111111;
                prop.icon.bitmap = nullptr;
                // Based on RSSI, select icon
                if (dtEspNowRssi() >= -40)
                    prop.icon = ESPNowSymbol3184x88;
                else if (dtEspNowRssi() >= -60)
                    prop.icon = ESPNowSymbol2184x88;
                else if (dtEspNowRssi() >= -80)
                    prop.icon = ESPNowSymbol1184x88;
                else if (dtEspNowRssi() > -255)
                    prop.icon = ESPNowSymbol0184x88;
                // Don't display a symbol if RSSI == -255
                if (prop.icon.bitmap != nullptr)
                {
                    prop.icon.xPos = packX;
                    pushIcon2x(prop);
                    packX += (2 * prop.icon.width) + iconGap;
                }
            }

            // Every active source pushes its own arrow icon at the same (x, y). The panel draws
            // in XOR, so two pushes of the same icon at the same spot cancel each other out and
            // the arrow silently disappears - e.g. a base casting over NTRIP while also
            // broadcasting over ESP-NOW would show no up arrow at all. Push each direction's
            // arrow at most once per refresh, regardless of how many sources are driving it. The
            // per-source flags are still individually cleared below - that bookkeeping ("this
            // source's pending data has been shown") is separate from "has the icon already been
            // drawn this frame."
            // Arrows and the mode icon are the fixed right-hand group - positioned at the end
            const size_t firstFixedIcon = iconPropertyList2x.size();
            bool downloadArrowShown = false;
            bool uploadArrowShown = false;

            if (dtActive())
            {
                // DisplayTest.ino scenario - arrows come from the scenario, not live RTCM traffic
                prop.duty = 0b11111111;
                if (dtScenario()->arrowDown)
                {
                    prop.icon = DownloadArrow184x88;
                    prop.icon.xPos = packX;
                    pushIcon2x(prop);
                    downloadArrowShown = true;
                }
                if (dtScenario()->arrowUp)
                {
                    prop.icon = UploadArrow184x88;
                    prop.icon.xPos = packX;
                    pushIcon2x(prop);
                    uploadArrowShown = true;
                }
            }
            else
            {
                if (dtBtConnected())
                {
                    if (bluetoothIncomingRTCM == true) // Download
                    {
                        if (!downloadArrowShown)
                        {
                            prop.icon = DownloadArrow184x88;
                            prop.duty = 0b11111111;
                            prop.icon.xPos = packX;
                            pushIcon2x(prop);
                            downloadArrowShown = true;
                        }
                        bluetoothIncomingRTCM = false;
                    }
                    if (bluetoothOutgoingRTCM == true) // Upload
                    {
                        if (!uploadArrowShown)
                        {
                            prop.icon = UploadArrow184x88;
                            prop.duty = 0b11111111;
                            prop.icon.xPos = packX;
                            pushIcon2x(prop);
                            uploadArrowShown = true;
                        }
                        bluetoothOutgoingRTCM = false;
                    }
                }

                if (espNowIsPaired())
                {
                    if (espNowIncomingRTCM == true) // Download
                    {
                        if (!downloadArrowShown)
                        {
                            prop.icon = DownloadArrow184x88;
                            prop.duty = 0b11111111;
                            prop.icon.xPos = packX;
                            pushIcon2x(prop);
                            downloadArrowShown = true;
                        }
                        espNowIncomingRTCM = false;
                    }
                    if (espNowOutgoingRTCM == true) // Upload
                    {
                        if (!uploadArrowShown)
                        {
                            prop.icon = UploadArrow184x88;
                            prop.duty = 0b11111111;
                            prop.icon.xPos = packX;
                            pushIcon2x(prop);
                            uploadArrowShown = true;
                        }
                        espNowOutgoingRTCM = false;
                    }
                }

                if (usbSerialIncomingRtcm)
                {
                    // Download
                    if (!downloadArrowShown)
                    {
                        prop.icon = DownloadArrow184x88;
                        prop.duty = 0b11111111;
                        prop.icon.xPos = packX;
                        pushIcon2x(prop);
                        downloadArrowShown = true;
                    }
                    usbSerialIncomingRtcm = false;
                }

                bool networkHasInternet = false;

    #ifdef COMPILE_ETHERNET
                if (networkInterfaceHasInternet(NETWORK_ETHERNET))
                    networkHasInternet = true;
    #endif // COMPILE_ETHERNET

    #ifdef COMPILE_WIFI
                if (networkInterfaceHasInternet(NETWORK_WIFI_STATION))
                    networkHasInternet = true;
    #endif // COMPILE_WIFI

    #ifdef COMPILE_CELLULAR
                if (networkInterfaceHasInternet(NETWORK_CELLULAR))
                    networkHasInternet = true;
    #endif // COMPILE_CELLULAR

                if (networkHasInternet)
                {
                    if (netIncomingRTCM == true) // Download
                    {
                        if (!downloadArrowShown)
                        {
                            prop.icon = DownloadArrow184x88;
                            prop.duty = 0b11111111;
                            prop.icon.xPos = packX;
                            pushIcon2x(prop);
                            downloadArrowShown = true;
                        }
                        netIncomingRTCM = false;
                    }
                    if (netOutgoingRTCM == true) // Upload
                    {
                        if (!uploadArrowShown)
                        {
                            prop.icon = UploadArrow184x88;
                            prop.duty = 0b11111111;
                            prop.icon.xPos = packX;
                            pushIcon2x(prop);
                            uploadArrowShown = true;
                        }
                        netOutgoingRTCM = false;
                    }
                }
            }

            // Both directions share one slot in the pack sequence (only one arrow bitmap is ever
            // queued per direction per refresh, per the dedup above) - advance packX by whichever
            // arrow(s) actually got shown.
            if (downloadArrowShown || uploadArrowShown)
                packX += (2 * DownloadArrow184x88.width) + iconGap;

            switch (dtSystemState()) // Dynamic Model / Base - last in the pack, before Battery
            {
            case (STATE_ROVER_NO_FIX):
            case (STATE_ROVER_FIX):
            case (STATE_ROVER_RTK_FLOAT):
            case (STATE_ROVER_RTK_FIX):
                paintDynamicModel(iconList, packX);
                break;
            case (STATE_BASE_TEMP_SETTLE):
            case (STATE_BASE_TEMP_SURVEY_STARTED): {
                prop.duty = 0b11111111;
                prop.icon = BaseTemporaryProperties.iconDisplay[present.display_type];
                prop.icon.xPos = packX;
                pushIcon2x(prop);
            }
            break;
            case (STATE_BASE_TEMP_TRANSMITTING): {
                prop.duty = 0b11111111;
                prop.icon = BaseTemporaryProperties.iconDisplay[present.display_type];
                prop.icon.xPos = packX;
                pushIcon2x(prop);
            }
            break;
            case (STATE_BASE_FIXED_TRANSMITTING): {
                prop.duty = 0b11111111;
                prop.icon = BaseFixedProperties.iconDisplay[present.display_type];
                prop.icon.xPos = packX;
                pushIcon2x(prop);
            }
            break;
            default:
                break;
            }

            // Fixed right-hand group, never moves: the mode icon (dynamic model / base type) sits
            // against the battery, and the arrow slot sits just left of it. The arrow slot is
            // reserved even while no arrow shows, so the left group doesn't reflow (and the serial
            // number doesn't change length) as the arrows blink with RTCM traffic.
            const uint8_t batteryLeftX = theDisplay->getWidth() - (2 * Battery_Width);
            const uint8_t modeWidth = dtInBaseMode() ? BaseTemporary_Width : DynamicModel_Width;
            const int16_t modeX = batteryLeftX - iconGap - (2 * modeWidth);
            const int16_t roverModeNudge = 2; // Dynamic model icons sit 2 px right of the base icons
            const int16_t arrowNudge = 4;     // Arrows sit 4 px right of the plain iconGap spacing
            uint8_t inkFirst = 0;
            uint8_t inkLast = DownloadArrow_Width - 1;
            iconInkColumns(DownloadArrow184x88, inkFirst, inkLast);
            const int16_t fixedLeftX = modeX - iconGap - (2 * (inkLast + 1)) + (2 * inkFirst) + arrowNudge;
            for (size_t i = firstFixedIcon; i < iconPropertyList2x.size(); i++)
            {
                iconProperty &icon = iconPropertyList2x[i].icon;
                if ((icon.bitmap == DownloadArrow184x88.bitmap) || (icon.bitmap == UploadArrow184x88.bitmap))
                {
                    // Right-align the arrow's ink against the mode icon
                    if (iconInkColumns(icon, inkFirst, inkLast))
                        icon.xPos = modeX - iconGap - (2 * (inkLast + 1)) + arrowNudge;
                }
                else
                    icon.xPos = modeX + (dtInBaseMode() ? 0 : roverModeNudge);
            }

            // Rule 2: pack the left group (BT, WiFi, cellular, ESP-NOW) by their inked columns
            // (many bitmaps have blank columns inside their cell), fit the serial number into
            // whatever is left before the fixed group, and only if even the smallest serial
            // doesn't fit, tighten the gaps
            const uint8_t tightGap = 2;
            uint8_t gap = iconGap;
            int16_t packWidth = packTopRowIcons(firstPackedIcon, firstFixedIcon, 0, gap, false);
            int16_t serialMaxWidth = fixedLeftX - packWidth - (2 * gap);
            if (serialMaxWidth < serialNumberMinWidth())
            {
                gap = tightGap;
                packWidth = packTopRowIcons(firstPackedIcon, firstFixedIcon, 0, gap, false);
                serialMaxWidth = fixedLeftX - packWidth - (2 * gap);
            }
            if (serialMaxWidth < 0)
                serialMaxWidth = 0;
            uint8_t serialWidth = paintSerial6digit(serialMaxWidth);
            packTopRowIcons(firstPackedIcon, firstFixedIcon, serialWidth + gap, gap, true);

            // Battery: fixed, right-anchored - the one top-row element that isn't part of the pack.
            // (Pushed by displayBatteryVsEthernet()/paintBatteryLevel(), called after setRadioIcons()
            // in displayUpdate() - see those functions for the 2x + right-anchor treatment.)

            // On 184x88: put the corrections source icon on the bottom, hugging the Logging icon.
            // Drawn at 2x (displayBitmap2x()), so every dimension below is doubled - width, height,
            // and yOffset (yOffset is a within-cell offset, part of the same doubled icon).
            static bool correctionsIconPosCalculated = false;
            static uint8_t correctionsIconYPos = 88;
            // Calculate the highest (lowest!) Y position for the corrections icon
            // Do it only once...
            if (!correctionsIconPosCalculated)
            {
                for (int i = 0; i < CORR_NUM; i++)
                    if ((88 - (2 * (correctionIconAttributes[i].yOffset + correctionIconAttributes[i].height))) <
                        correctionsIconYPos)
                        correctionsIconYPos =
                            88 - (2 * (correctionIconAttributes[i].yOffset + correctionIconAttributes[i].height));
                correctionsIconPosCalculated = true;
            }

            if (dtInRoverMode() == true)
            {
                CORRECTION_ID_T correctionSource = dtCorrectionSource();
                if (correctionSource < CORR_NUM)
                {
                    // Gap is measured from the icon's real pixels, not its nominal cell, so narrow
                    // icons sit the same distance from the Logging icon as wide ones
                    const uint8_t iconGap = 2;
                    prop.duty = 0b11111111;
                    prop.icon.bitmap = correctionIconAttributes[correctionSource].pointer;
                    prop.icon.width = correctionIconAttributes[correctionSource].width;
                    prop.icon.height = correctionIconAttributes[correctionSource].height;
                    prop.icon.xPos =
                        LoggingIconXPos184x88 - iconGap - (2 * correctionIconAttributes[correctionSource].width);
                    prop.icon.yPos = correctionsIconYPos + (2 * correctionIconAttributes[correctionSource].yOffset);
                    pushIcon2x(prop);
                }
            }
            else if (dtInBaseMode() == true)
            {
                // Size the icon zone exactly to fit every active broadcast icon so none are dropped
                uint8_t zoneLeftEdge = LoggingIconXPos184x88 - baseBroadcastIconsTotalWidth();
                paintBaseBroadcastIcons(iconList, LoggingIconXPos184x88, zoneLeftEdge, 88);
            }
        }
    }
}

// Bluetooth is in left position
// Set Bluetooth icons (MAC, Connected, arrows) in left position
// This is 64x48-specific
void setBluetoothIcon_OneRadio(std::vector<iconPropertyBlinking> *iconList)
{
    if (bluetoothGetState() != BT_CONNECTED)
        paintMACAddress4digit(0, 3);
    else // if (bluetoothGetState() == BT_CONNECTED)
    {
        if (bluetoothIncomingRTCM == true || bluetoothOutgoingRTCM == true) // Share the spot?
        {
            iconPropertyBlinking prop;
            prop.icon = BTSymbolLeft64x48;
            prop.duty = 0b00001111;
            iconList->push_back(prop);

            // Share the spot. Determine if we need to indicate Up, or Down
            if (bluetoothIncomingRTCM == true)
            {
                prop.icon = DownloadArrowLeft64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                bluetoothIncomingRTCM = false; // Reset, set during UART RX task.
            }
            else // if (bluetoothOutgoingRTCM == true)
            {
                prop.icon = UploadArrowLeft64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                bluetoothOutgoingRTCM = false; // Reset, set during UART BT send bytes task.
            }
        }
        else
        {
            iconPropertyBlinking prop;
            prop.icon = BTSymbolLeft64x48;
            prop.duty = 0b11111111;
            iconList->push_back(prop);
        }
    }
}

// Bluetooth is in center position
// Set Bluetooth icons (MAC, Connected, arrows) in left position
// This is 64x48-specific
void setBluetoothIcon_TwoRadios(std::vector<iconPropertyBlinking> *iconList)
{
    if (bluetoothGetState() != BT_CONNECTED)
        paintMACAddress2digit(14, 3);
    else // if (bluetoothGetState() == BT_CONNECTED)
    {
        if (bluetoothIncomingRTCM == true || bluetoothOutgoingRTCM == true) // Share the spot?
        {
            iconPropertyBlinking prop;
            prop.icon = BTSymbolCenter64x48;
            prop.duty = 0b00001111;
            iconList->push_back(prop);

            // Share the spot. Determine if we need to indicate Up, or Down
            if (bluetoothIncomingRTCM == true)
            {
                prop.icon = DownloadArrowCenter64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                bluetoothIncomingRTCM = false; // Reset, set during UART RX task.
            }
            else // if (bluetoothOutgoingRTCM == true)
            {
                prop.icon = UploadArrowCenter64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                bluetoothOutgoingRTCM = false; // Reset, set during UART BT send bytes task.
            }
        }
        else
        {
            iconPropertyBlinking prop;
            prop.icon = BTSymbolCenter64x48;
            prop.duty = 0b11111111;
            iconList->push_back(prop);
        }
    }
}

// Bluetooth is in center position
// Set ESP Now icon (Solid, arrows, blinking) in left position
// This is 64x48-specific
void setESPNowIcon_TwoRadios(std::vector<iconPropertyBlinking> *iconList)
{
    if (espNowIsPaired())
    {
        if (espNowIncomingRTCM == true || espNowOutgoingRTCM == true)
        {
            iconPropertyBlinking prop;
            prop.duty = 0b00001111;
            // Based on RSSI, select icon
            if (espNowRSSI >= -40)
                prop.icon = ESPNowSymbol3Left64x48;
            else if (espNowRSSI >= -60)
                prop.icon = ESPNowSymbol2Left64x48;
            else if (espNowRSSI >= -80)
                prop.icon = ESPNowSymbol1Left64x48;
            else // if (espNowRSSI > -255)
                prop.icon =
                    ESPNowSymbol0Left64x48; // Always show the symbol because we've got incoming or outgoing data
            iconList->push_back(prop);

            // Share the spot. Determine if we need to indicate Up, or Down
            if (espNowIncomingRTCM == true)
            {
                prop.icon = DownloadArrowLeft64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                espNowIncomingRTCM = false; // Reset, set during ESP Now data received call back
            }
            else // if (espNowOutgoingRTCM == true)
            {
                prop.icon = UploadArrowLeft64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                espNowOutgoingRTCM = false; // Reset, set during espNowProcessRTCM()
            }
        }
        else
        {
            iconPropertyBlinking prop;
            prop.duty = 0b11111111;
            prop.icon.bitmap = nullptr;
            // TODO: check this. Surely we want to indicate the correct signal level with no incoming RTCM?
            if (espNowIncomingRTCM == true)
            {
                // Based on RSSI, select icon
                if (espNowRSSI >= -40)
                    prop.icon = ESPNowSymbol3Left64x48;
                else if (espNowRSSI >= -60)
                    prop.icon = ESPNowSymbol2Left64x48;
                else if (espNowRSSI >= -80)
                    prop.icon = ESPNowSymbol1Left64x48;
                else if (espNowRSSI > -255)
                    prop.icon = ESPNowSymbol0Left64x48;
                // Don't display a symbol if RSSI == -255
            }
            else // ESP radio is active, but not receiving RTCM
            {
                prop.icon = ESPNowSymbol3Left64x48; // Full symbol
            }
            if (prop.icon.bitmap != nullptr)
                iconList->push_back(prop);
        }
    }
    else // We are not paired, blink icon
    {
        iconPropertyBlinking prop;
        prop.duty = 0b00001111;
        prop.icon = ESPNowSymbol3Left64x48; // Full symbol
        iconList->push_back(prop);
    }
}

// Bluetooth is in center position
// Set WiFi icon (Solid, arrows, blinking) in left position
// This is 64x48-specific
void setWiFiIcon_TwoRadios(std::vector<iconPropertyBlinking> *iconList)
{
    iconPropertyBlinking prop;

#ifdef COMPILE_WIFI
    if (networkInterfaceHasInternet(NETWORK_WIFI_STATION))
    {
        if (netIncomingRTCM || netOutgoingRTCM)
        {
            displayWiFiIcon(iconList, prop, ICON_POSITION_LEFT, 0b00001111);

            // Share the spot. Determine if we need to indicate Up, or Down
            if (netIncomingRTCM)
            {
                prop.icon = DownloadArrowLeft64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                netIncomingRTCM = false; // Reset, set during NTRIP Client
            }
            else // if (netOutgoingRTCM == true)
            {
                prop.icon = UploadArrowLeft64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                netOutgoingRTCM = false; // Reset, set during NTRIP Server
            }
        }
        else
        {
            displayWiFiIcon(iconList, prop, ICON_POSITION_LEFT, 0b11111111);
        }
    }
    else // We are not paired, blink icon
    {
        displayWiFiNotOnlineIcon(iconList, prop, ICON_POSITION_LEFT, 0b00001111);
    }
#endif // COMPILE_WIFI
}

// Bluetooth is in center position
// Set WiFi icon (Solid, arrows, blinking) in right position
// This is 64x48-specific
void setWiFiIcon_ThreeRadios(std::vector<iconPropertyBlinking> *iconList)
{
    iconPropertyBlinking prop;

#ifdef COMPILE_WIFI
    if (networkInterfaceHasInternet(NETWORK_WIFI_STATION))
    {
        if (netIncomingRTCM || netOutgoingRTCM)
        {
            displayWiFiIcon(iconList, prop, ICON_POSITION_RIGHT, 0b00001111);

            // Share the spot. Determine if we need to indicate Up, or Down
            if (netIncomingRTCM)
            {
                prop.icon = DownloadArrowRight64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                netIncomingRTCM = false; // Reset, set during NTRIP Client
            }
            else // if (netOutgoingRTCM == true)
            {
                prop.icon = UploadArrowRight64x48;
                prop.duty = 0b11110000;
                iconList->push_back(prop);
                netOutgoingRTCM = false; // Reset, set during NTRIP Server
            }
        }
        else
            displayWiFiIcon(iconList, prop, ICON_POSITION_RIGHT, 0b11111111);
    }
    else // We are not paired, blink icon
        displayWiFiNotOnlineIcon(iconList, prop, ICON_POSITION_RIGHT, 0b00001111);
#endif // COMPILE_WIFI
}

// Bluetooth and ESP Now icons off. WiFi in middle on small displays, upper-left corner on
// larger displays (128x64 / 184x88) where the web config screen instead uses a bigger
// font for the SSID/IP text, filling the top-center area the icon used to occupy.
// Blink while no clients are connected
// This is used on all displays
void setWiFiIcon(std::vector<iconPropertyBlinking> *iconList)
{
    if (online.display == true)
    {
        iconPropertyBlinking icon;
        icon.icon.bitmap = &WiFi_Symbol_3;
        icon.icon.width = WiFi_Symbol_Width;
        icon.icon.height = WiFi_Symbol_Height;
        if (present.display_type == DISPLAY_64x48)
        {
            icon.icon.xPos = (theDisplay->getWidth() / 2) - (icon.icon.width / 2);
            icon.icon.yPos = 0;
        }
        else
        {
            icon.icon.xPos = 1;
            icon.icon.yPos = 1;
        }

        if (present.display_type == DISPLAY_184x88)
            icon.duty = 0b11111111;
        else
#ifdef COMPILE_WIFI
        if (networkInterfaceHasInternet(NETWORK_WIFI_STATION) || wifiSoftApConnected == true)
            icon.duty = 0b11111111;
        else
#endif // COMPILE_WIFI
            icon.duty = 0b01010101;

        iconList->push_back(icon);
    }
}

// Based on system state, turn on the various Rover, Base, Fixed Base icons
void setModeIcon(std::vector<iconPropertyBlinking> *iconList)
{
    switch (systemState)
    {
    case (STATE_ROVER_NOT_STARTED):
        break;
    case (STATE_ROVER_CONFIG_WAIT):
        break;
    case (STATE_ROVER_NO_FIX):
        paintDynamicModel(iconList, -1);
        break;
    case (STATE_ROVER_FIX):
        paintDynamicModel(iconList, -1);
        break;
    case (STATE_ROVER_RTK_FLOAT):
        paintDynamicModel(iconList, -1);
        break;
    case (STATE_ROVER_RTK_FIX):
        paintDynamicModel(iconList, -1);
        break;

    case (STATE_BASE_CASTER_NOT_STARTED):
    case (STATE_BASE_ASSIST_NOT_STARTED):
    case (STATE_BASE_NOT_STARTED):
    case (STATE_BASE_CONFIG_WAIT):
        // Do nothing. Static display shown during state change.
        break;
    case (STATE_BASE_TEMP_SETTLE): {
        iconPropertyBlinking prop;
        prop.duty = 0b00001111;
        prop.icon = BaseTemporaryProperties.iconDisplay[present.display_type];
        iconList->push_back(prop);
    }
    break;
    case (STATE_BASE_TEMP_SURVEY_STARTED): {
        iconPropertyBlinking prop;
        prop.duty = 0b00001111;
        prop.icon = BaseTemporaryProperties.iconDisplay[present.display_type];
        iconList->push_back(prop);
    }
    break;
    case (STATE_BASE_TEMP_TRANSMITTING): {
        iconPropertyBlinking prop;
        prop.duty = 0b11111111;
        prop.icon = BaseTemporaryProperties.iconDisplay[present.display_type];
        iconList->push_back(prop);
    }
    break;
    case (STATE_BASE_FIXED_NOT_STARTED):
        // Do nothing. Static display shown during state change.
        break;
    case (STATE_BASE_FIXED_TRANSMITTING): {
        iconPropertyBlinking prop;
        prop.duty = 0b11111111;
        prop.icon = BaseFixedProperties.iconDisplay[present.display_type];
        iconList->push_back(prop);
    }
    break;

    case (STATE_NTPSERVER_NOT_STARTED):
    case (STATE_NTPSERVER_NO_SYNC):
    case (STATE_NTPSERVER_SYNC):
        break;

    default:
        break;
    }
}

/*
               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
  17|
  18|
  19|
  20|
  21|                           ***               ***      ***
  22|                          *   *             *   *    *   *
  23|                          *   *             *   *    *   *
  24|                  **       * *               * *      * *
  25|                  **        *                 *        *
  26|                           * *               * *      * *
  27|                          *   *             *   *    *   *
  28|                          *   *             *   *    *   *
  29|                  **      *   *     **      *   *    *   *
  30|                  **       ***      **       ***      ***
  31|
  32|
*/

// Display horizontal accuracy
void paintHorizontalAccuracy(displayCoords textCoords)
{
    if (present.display_type == DISPLAY_184x88)
    {
        // Build the text so printColonText() can drop everything but the colon
        char hpaText[12];
        float hpa = dtHorizontalAccuracy();
        if (dtOnlineGnss() == false)
            snprintf(hpaText, sizeof(hpaText), ":N/A");
        else if (hpa > 30.0)
            snprintf(hpaText, sizeof(hpaText), ":>30m");
        else if (hpa >= 10.0)
            snprintf(hpaText, sizeof(hpaText), ":%.1f", hpa); // Down to decimeter
        else if (hpa >= 1.0)
            snprintf(hpaText, sizeof(hpaText), ":%.2f", hpa); // Down to centimeter
        else
            snprintf(hpaText, sizeof(hpaText), ":.%03d", (int)(hpa * 1000)); // Millimeter, no leading zero
        // Colon in 10x20 as always; the value in big digits if they fit before the SIV icon
        // (one blank column), else the whole thing in 10x20
        uint8_t first;
        uint8_t last;
        iconProperty sivIcon = SIVIconProperties.iconDisplay[DISPLAY_184x88];
        uint8_t maxX = sivIcon.xPos - 5 - 2; // paintSIVIcon() nudges the rover SIV icon 5 px left
        if (iconInkColumns(sivIcon, first, last))
            maxX += 2 * first;
        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20);
        theDisplay->setCursor(textCoords.x, textCoords.y);
        theDisplay->print(":");
        if (printBigDigits(textCoords.x + bigDigitsColonOffset, textCoords.y, &hpaText[1], maxX) == 0)
            printColonText(textCoords.x, textCoords.y, hpaText);
        return;
    }

    theDisplay->setCursor(textCoords.x, textCoords.y); // x, y
    theDisplay->print(":");

    float hpa = dtHorizontalAccuracy();

    if (dtOnlineGnss() == false)
    {
        theDisplay->print("N/A");
    }
    else if (hpa > 30.0)
    {
        theDisplay->print(">30m");
    }
    else if (hpa >= 10.0)
    {
        theDisplay->print(hpa, 1); // Print down to decimeter
    }
    else if (hpa >= 1.0)
    {
        theDisplay->print(hpa, 2); // Print down to centimeter
    }
    else
    {
        theDisplay->print(".");                        // Remove leading zero
        theDisplay->printf("%03d", (int)(hpa * 1000)); // Print down to millimeter
    }
}

// Display clock with moving hands
void paintClock(std::vector<iconPropertyBlinking> *iconList, bool blinking)
{
    // Animate icon to show system running. The 2* makes the blink correct
    static uint8_t clockIconDisplayed = (2 * CLOCK_ICON_STATES) - 1;
    clockIconDisplayed++;                          // Goto next icon
    clockIconDisplayed %= (2 * CLOCK_ICON_STATES); // Wrap

    iconPropertyBlinking prop;
    prop.icon = ClockIconProperties.iconDisplay[clockIconDisplayed / 2][present.display_type];
    if (blinking)
        prop.duty = 0b01010101;
    else
        prop.duty = 0b11111111;
    iconList->push_back(prop);

    displayCoords textCoords;
    textCoords.x = prop.icon.xPos + prop.icon.width + 1;
    textCoords.y = prop.icon.yPos + 2;

    paintClockAccuracy(textCoords);
}

// Display clock accuracy
void paintClockAccuracy(displayCoords textCoords)
{
    theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16);                 // Set font to type 1: 8x16
    theDisplay->setCursor(textCoords.x, textCoords.y); // x, y
    theDisplay->print(":");

    uint32_t timeAccuracy = gnss->getTimeAccuracy();

    if (online.gnss == false)
    {
        theDisplay->print(" N/A");
    }
    else if (timeAccuracy < 10) // 9 or less : show as 9ns
    {
        theDisplay->print(timeAccuracy);
        displayBitmap(textCoords.x + 20, textCoords.y, Millis_Icon_Width, Millis_Icon_Height, Nanos_Icon);
    }
    else if (timeAccuracy < 100) // 99 or less : show as 99ns
    {
        theDisplay->print(timeAccuracy);
        displayBitmap(textCoords.x + 28, textCoords.y, Millis_Icon_Width, Millis_Icon_Height, Nanos_Icon);
    }
    else if (timeAccuracy < 10000) // 9999 or less : show as 9.9μs
    {
        theDisplay->print(timeAccuracy / 1000);
        theDisplay->print(".");
        theDisplay->print((timeAccuracy / 100) % 10);
        displayBitmap(textCoords.x + 36, textCoords.y, Millis_Icon_Width, Millis_Icon_Height, Micros_Icon);
    }
    else if (timeAccuracy < 100000) // 99999 or less : show as 99μs
    {
        theDisplay->print(timeAccuracy / 1000);
        displayBitmap(textCoords.x + 28, textCoords.y, Millis_Icon_Width, Millis_Icon_Height, Micros_Icon);
    }
    else if (timeAccuracy < 10000000) // 9999999 or less : show as 9.9ms
    {
        theDisplay->print(timeAccuracy / 1000000);
        theDisplay->print(".");
        theDisplay->print((timeAccuracy / 100000) % 10);
        displayBitmap(textCoords.x + 36, textCoords.y, Millis_Icon_Width, Millis_Icon_Height, Millis_Icon);
    }
    else // if (timeAccuracy >= 100000)
    {
        theDisplay->print(">10");
        displayBitmap(textCoords.x + 36, textCoords.y, Millis_Icon_Width, Millis_Icon_Height, Millis_Icon);
    }
}

/*
               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
   0|                                  **
   1|                                  **
   2|                               ******
   3|                              *      *
   4|                            * * **** * *
   5|                            * * **** * *
   6|                            * *      * *
   7|                            * *      * *
   8|                            * *      * *
   9|                            * *      * *
  10|                              *      *
  11|                               ******
  12|
*/

// Draw the rover icon depending on screen
// xOverride >= 0 repositions the icon (184x88's dynamic top-row pack, rule 1); pass -1 to keep the
// icon's own baked-in position (used as-is by the 64x48/128x64 callers).
// The icons.h dynamic model icon for the GNSS's current setting (or the DisplayTest.ino
// scenario's), or nullptr when there is none to show
const iconProperties *dynamicModelIconProperties()
{
    const iconProperties *testModel = dtDynamicModel();
    if (testModel != nullptr)
        return testModel;

    if (!present.dynamicModel || !online.gnss)
        return nullptr;

    if (present.gnss_zedf9p || present.gnss_zedx20p)
    {
#ifdef COMPILE_ZED
        // Display icon associated with current Dynamic Model
        switch (settings.dynamicModel)
        {
        default:
            break;

        case (DYN_MODEL_PORTABLE): // 0
            return &DynamicModel_1_Properties;
        case (DYN_MODEL_STATIONARY): // 2
            return &DynamicModel_2_Properties;
        case (DYN_MODEL_PEDESTRIAN):
            return &DynamicModel_3_Properties;
        case (DYN_MODEL_AUTOMOTIVE):
            return &DynamicModel_4_Properties;
        case (DYN_MODEL_SEA):
            return &DynamicModel_5_Properties;
        case (DYN_MODEL_AIRBORNE1g):
            return &DynamicModel_6_Properties;
        case (DYN_MODEL_AIRBORNE2g):
            return &DynamicModel_7_Properties;
        case (DYN_MODEL_AIRBORNE4g):
            return &DynamicModel_8_Properties;
        case (DYN_MODEL_WRIST):
            return &DynamicModel_9_Properties;
        case (DYN_MODEL_BIKE):
            return &DynamicModel_10_Properties;
        case (DYN_MODEL_MOWER):
            return &DynamicModel_11_Properties;
        case (DYN_MODEL_ESCOOTER):
            return &DynamicModel_12_Properties;
        }
#endif // COMPILE_ZED
    }
    else if (present.gnss_um980)
    {
#ifdef COMPILE_UM980
        // Display icon associated with current Dynamic Model
        switch (settings.dynamicModel)
        {
        default:
            break;

        case UM980_DYN_MODEL_SURVEY:
            return &DynamicModel_2_Properties; // Stationary
        case UM980_DYN_MODEL_UAV:
            return &DynamicModel_6_Properties; // Airborne1g
        case UM980_DYN_MODEL_AUTOMOTIVE:
            return &DynamicModel_4_Properties; // Automotive
        }
#endif // COMPILE_UM980
    }
    else if (present.gnss_mosaicX5)
    {
#ifdef COMPILE_MOSAICX5
        // Display icon associated with current Dynamic Model
        switch (settings.dynamicModel)
        {
        default:
            break;

        case MOSAIC_DYN_MODEL_STATIC:
        case MOSAIC_DYN_MODEL_QUASISTATIC:
            return &DynamicModel_2_Properties; // Stationary
        case MOSAIC_DYN_MODEL_PEDESTRIAN:
            return &DynamicModel_3_Properties; // Pedestrian
        case MOSAIC_DYN_MODEL_AUTOMOTIVE:
        case MOSAIC_DYN_MODEL_RACECAR:
            return &DynamicModel_4_Properties; // Automotive
        case MOSAIC_DYN_MODEL_HEAVYMACHINERY:
            return &DynamicModel_Tractor_Props; // Tractor
        case MOSAIC_DYN_MODEL_UAV:
            return &DynamicModel_6_Properties; // Airborne1g
        case MOSAIC_DYN_MODEL_UNLIMITED:
            return &DynamicModel_8_Properties; // Airborne4g
        }
#endif // COMPILE_MOSAICX5
    }
    else if (present.gnss_lg290p && present.dynamicModel)
    {
#ifdef COMPILE_LG290P
        // Display icon associated with current navigation mode
        switch (settings.dynamicModel)
        {
        default:
            break;

        case LG290P_NAV_MODE_NORMAL:
            return &DynamicModel_1_Properties; // Portable - or Automotive?
        case LG290P_NAV_MODE_DYNAMIC:
            return &DynamicModel_6_Properties; // Airborne1g
        case LG290P_NAV_MODE_MOWER:
            return &DynamicModel_11_Properties; // Mower
        case LG290P_NAV_MODE_AGRICULTURE:
            return &DynamicModel_Tractor_Props; // Tractor
        }
#endif // COMPILE_LG290P
    }
    return nullptr;
}

void paintDynamicModel(std::vector<iconPropertyBlinking> *iconList, int16_t xOverride)
{
    const iconProperties *model = dynamicModelIconProperties();
    if (model == nullptr)
        return;

    iconPropertyBlinking prop;
    prop.icon = model->iconDisplay[present.display_type];
    prop.duty = 0b11111111;
    if (prop.icon.bitmap == nullptr)
        return;

    if (xOverride >= 0)
    {
        prop.icon.xPos = (uint8_t)xOverride;
        pushIcon2x(prop);
    }
    else
        iconList->push_back(prop);
}

void displayBatteryVsEthernet(std::vector<iconPropertyBlinking> *iconList)
{
    if (dtHasBattery()) // Product has a battery
        paintBatteryLevel(iconList);
#ifdef COMPILE_ETHERNET
    else // if (present.ethernet_ws5500 == true)
    {
        if (!networkInterfaceHasInternet(NETWORK_ETHERNET))
            return; // Only display the Ethernet icon if we are successfully connected (no blinking)

        iconPropertyBlinking prop;
        prop.icon = EthernetIconProperties.iconDisplay[present.display_type];
        prop.duty = 0b11111111;
        iconList->push_back(prop);
    }
#endif // COMPILE_ETHERNET
}

void displaySivVsOpenShort(std::vector<iconPropertyBlinking> *iconList)
{
    if (dtSupportsAntennaShortOpen() == false)
    {
        displayCoords textCoords = paintSIVIcon(iconList, nullptr, 0b11111111);
        paintSIVText(textCoords);
    }
    else
    {
        displayCoords textCoords;

        if (dtAntennaShorted())
        {
            textCoords = paintSIVIcon(iconList, &ShortIconProperties, 0b01010101);
        }
        else if (dtAntennaOpen())
        {
            textCoords = paintSIVIcon(iconList, &OpenIconProperties, 0b01010101);
        }
        else
        {
            textCoords = paintSIVIcon(iconList, nullptr, 0b11111111);
        }

        paintSIVText(textCoords);
    }
}

// Returns the x just past the SIV count (128x64: undefined/unused; 184x88: see paintRTCM() rule 4).
uint8_t displayBaseSiv(std::vector<iconPropertyBlinking> *iconList)
{
    // Display SIV during Base - but only on 128x64 / 184x88 displays. 64x48 has no room.
    if ((present.display_type == DISPLAY_128x64) || (present.display_type == DISPLAY_184x88))
    {
        displayCoords textCoords = paintSIVIcon(iconList, &BaseSIVIconProperties, 0b11111111);

        // 128x64: a blinking antenna short / open icon takes the satellite dish's place. At the rover SIV
        // position, where the Time: and RTCM: labels are, it would overlap the dish.
        if ((present.display_type == DISPLAY_128x64) && dtSupportsAntennaShortOpen())
        {
            if (dtAntennaShorted())
            {
                iconList->back().icon.bitmap = ShortIconProperties.iconDisplay[DISPLAY_128x64].bitmap;
                iconList->back().duty = 0b01010101;
            }
            else if (dtAntennaOpen())
            {
                iconList->back().icon.bitmap = OpenIconProperties.iconDisplay[DISPLAY_128x64].bitmap;
                iconList->back().duty = 0b01010101;
            }
        }
        return paintSIVText(textCoords);
    }
    return 0;
}

// 184x88: top Y for a 2x middle-band icon (crosshair, SIV, tilt) whose 1x height is
// iconHeight, centering it on the 10x20 text row (y=34..53) the HPA and SIV counts use.
// The icons.h Y constants are the text row, and are shared with the survey-in labels.
uint8_t middleBandIconY184x88(uint8_t iconHeight)
{
    const uint8_t middleBandCenter = 44;
    return middleBandCenter - iconHeight; // Half of the 2x height
}

void displayTiltIcon(std::vector<iconPropertyBlinking> *iconList)
{
#ifdef COMPILE_IM19_IMU
    // Display tilt icon - but only on 128x64 / 184x88 displays. 64x48 has no room.
    if ((present.display_type == DISPLAY_128x64) || (present.display_type == DISPLAY_184x88))
    {
        if (dtTiltCorrecting())
        {
            const iconProperties *icon = &TiltIconProperties;
            iconPropertyBlinking prop;
            prop.icon = icon->iconDisplay[present.display_type];
            prop.duty = 0b11111111;
            if (present.display_type == DISPLAY_184x88)
            {
                // X is already 2x-correct - see TiltIconXPos184x88 (icons.h)
                prop.icon.yPos = middleBandIconY184x88(prop.icon.height);
                pushIcon2x(prop);
            }
            else
                iconList->push_back(prop);
        }
    }
#endif
}

void displayHorizontalAccuracy(std::vector<iconPropertyBlinking> *iconList, const iconProperties *icon, uint8_t duty)
{
    iconPropertyBlinking prop;
    prop.icon = icon->iconDisplay[present.display_type];
    prop.duty = duty;

    displayCoords textCoords;

    if (present.display_type == DISPLAY_184x88)
    {
        textCoords.x = prop.icon.xPos + (2 * prop.icon.width) + 2;
        textCoords.y = prop.icon.yPos - 2;
        prop.icon.yPos = middleBandIconY184x88(prop.icon.height);
        pushIcon2x(prop);

        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20); // Set font to 10x20
    }
    else
    {
        iconList->push_back(prop);
        textCoords.x = prop.icon.xPos + 16;
        textCoords.y = prop.icon.yPos + 2;

        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16); // Set font to type 1: 8x16
    }

    paintHorizontalAccuracy(textCoords);
}

void displayRTKAccuracy(std::vector<iconPropertyBlinking> *iconList, const iconProperties *icon, bool fixed)
{
    iconPropertyBlinking prop;

    prop.icon = icon->iconDisplay[present.display_type];
    prop.duty = fixed ? 0b11111111 : 0b01010101;

    // On e-paper:
    //    RTK Float: CrossHairDualProperties - no blink
    //    RTK Fixed: CrossHairBoldProperties - no blink
    //    PPP Converging : CrossHairPppConvergedProperties - no blink
    //    PPP Converged : CrossHairPppConvergedBoldProperties - no blink
    if (present.display_type == DISPLAY_184x88)
    {
        if (icon == &CrossHairDualProperties)
        {
            if (fixed)
            {
                prop.icon = CrossHairBoldProperties.iconDisplay[present.display_type];
                prop.duty = 0b11111111;
            }
            else // Float
            {
                // prop.icon is already pointing at CrossHairDual
                prop.duty = 0b11111111;
            }
        }
        if (icon == &CrossHairPppConvergedProperties)
        {
            if (fixed) // Converged
            {
                prop.icon = CrossHairPppConvergedBoldProperties.iconDisplay[present.display_type];
                prop.duty = 0b11111111;
            }
            else // Converging
            {
                // prop.icon is already pointing at CrossHairPppConvergedProperties
                prop.duty = 0b11111111;
            }
        }
    }

    displayCoords textCoords;

    if (present.display_type == DISPLAY_184x88)
    {
        textCoords.x = prop.icon.xPos + (2 * prop.icon.width) + 2;
        textCoords.y = prop.icon.yPos - 2;
        prop.icon.yPos = middleBandIconY184x88(prop.icon.height);
        pushIcon2x(prop);

        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20); // Set font to 10x20
    }
    else
    {
        iconList->push_back(prop);
        textCoords.x = prop.icon.xPos + 16;
        textCoords.y = prop.icon.yPos + 2;

        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16); // Set font to type 1: 8x16
    }

    paintHorizontalAccuracy(textCoords);
}

/*
               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
  35|
  36|   **
  37|   * *                    ***      ***
  38|   *  *   *              *   *    *   *
  39|   *   * *               *   *    *   *
  40|    *   *        **       * *      * *
  41|    *    *       **        *        *
  42|     *    *               * *      * *
  43|     **    *             *   *    *   *
  44|     ****   *            *   *    *   *
  45|     **  ****    **      *   *    *   *
  46|     **          **       ***      ***
  47|   ******
*/

// Select satellite icon and draw sats in view
// Blink icon if no fix
displayCoords paintSIVIcon(std::vector<iconPropertyBlinking> *iconList, const iconProperties *icon, uint8_t duty)
{
    if (icon == nullptr) // Not short or open, so decide which icon to use
    {
        if (dtOnlineGnss())
        {
            // Determine which icon to display
            if (dtPppIcon())
                icon = &PppIconProperties;
            else if (dtLbandIcon())
                icon = &LBandIconProperties;
            else
                icon = &SIVIconProperties;

            // if in base mode, don't blink
            if (dtInBaseMode() == true)
            {
                // override duty - solid satellite dish icon regardless of fix state
                duty = 0b11111111;
            }

            // Determine if there is a fix
            else if (dtIsFixed() == false)
            {
                // override duty - blink satellite dish icon if we don't have a fix
                duty = 0b01010101;
            }
        } // End gnss online
        else
        {
            icon = &SIVIconProperties;
        }
    }

    displayCoords textCoords;

    if ((present.display_type == DISPLAY_184x88) && (icon == &BaseSIVIconProperties))
    {
        // Base SIV moves to the far left (x=0) and draws at 2x, on the same row rover's SIV icon
        // uses (SIVIconYPos184x88) rather than the old shifted-down position - that shift existed
        // to clear the two-line "Xmitting" + "RTCM:nnn" text, which paintRTCM() no longer draws
        // (merged into one line on this same row - epaper_update.md Section 9/11, rules 3-4).
        iconPropertyBlinking prop;
        prop.icon = icon->iconDisplay[present.display_type];
        prop.icon.xPos = 0;
        prop.icon.yPos = middleBandIconY184x88(prop.icon.height);
        prop.duty = duty;
        pushIcon2x(prop);

        textCoords.x = (2 * prop.icon.width) + 2;
        textCoords.y = SIVIconYPos184x88 + 1;
        return textCoords;
    }

    iconPropertyBlinking prop;
    prop.icon = icon->iconDisplay[present.display_type];
    prop.duty = duty;

    if (present.display_type == DISPLAY_184x88)
    {
        // Rover SIV/PPP/L-Band/Short/Open icon, drawn at 2x. Nudged 5px left of its baked-in
        // icons.h position (SIVIconXPos184x88) so the 2x ":nn" text after it doesn't touch the
        // 2x, right-anchored Tilt icon - done here rather than changing SIVIconXPos184x88 itself,
        // since that constant is shared with paintBaseTempSurveyStarted()'s "Time:" label, which
        // stays exactly as it is (untouched by this round of changes).
        prop.icon.xPos -= 5;
        textCoords.x = prop.icon.xPos + (2 * prop.icon.width) + 2;
        textCoords.y = prop.icon.yPos + 1;
        prop.icon.yPos = middleBandIconY184x88(prop.icon.height);
        pushIcon2x(prop);
        return textCoords;
    }

    textCoords.x = icon->iconDisplay[present.display_type].xPos + icon->iconDisplay[present.display_type].width + 2;
    textCoords.y = icon->iconDisplay[present.display_type].yPos + 1;
    iconList->push_back(prop);

    return textCoords;
}

void nudgeAndPrintSIV(displayCoords textCoords, uint8_t siv)
{
    if (present.display_type == DISPLAY_64x48)
    {
        // Always nudge, even if 1 digit, to avoid small jump when
        // siv goes into 2 digits
        theDisplay->setCursor(textCoords.x - 1, textCoords.y); // x, y
        if (siv >= 10)
        {
            theDisplay->print(siv / 10);
            theDisplay->setCursor(textCoords.x + 7, textCoords.y); // x, y
            theDisplay->print(siv % 10);
        }
        else
        {
            theDisplay->print(siv); // Left-justify 1 digit
        }
    }
    else
    {
        // On 128x64, there's no need to nudge
        theDisplay->setCursor(textCoords.x, textCoords.y); // x, y
        theDisplay->print(siv);                            // 1 or 2 digits
    }
}

// Returns the x just past the last printed character, so paintRTCM() can center the merged base
// status line in whatever room is left to the right of it (epaper_update.md Section 9/11, rule 4).
uint8_t paintSIVText(displayCoords textCoords)
{
    if (present.display_type == DISPLAY_184x88)
    {
        textCoords.y -= 2;

        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20); // Set font to 10x20
    }
    else
    {
        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16); // Set font to type 1: 8x16
    }
    theDisplay->setCursor(textCoords.x, textCoords.y); // x, y

    uint8_t siv = dtSatellitesInView();
    if (siv > 99)
    {
        theDisplay->print(">");
        siv = 99; // Limit SIV to two digits
    }
    else
    {
        // 184x88: colon 2 px left of the text x, clear of the 2x SIV icon's text gap
        if (present.display_type == DISPLAY_184x88)
            theDisplay->setCursor(textCoords.x - 2, textCoords.y);
        theDisplay->print(":");
    }

    if (present.display_type == DISPLAY_184x88)
    {
        // Big digits if they fit: before the tilt icon on a rover (one blank column), else the
        // panel edge. Falls through to the 10x20 digits below if they don't (or for "X").
        char digits[4] = "X";
        if (dtOnlineGnss())
            snprintf(digits, sizeof(digits), "%d", ((dtInBaseMode() == false) && (dtIsFixed() == false)) ? 0 : siv);
        uint8_t maxX = theDisplay->getWidth() - 1;
        if (dtInRoverMode() && dtTiltCorrecting())
            maxX = TiltIconXPos184x88 - 2;
        uint8_t endX = printBigDigits(textCoords.x - 2 + bigDigitsColonOffset, textCoords.y, digits, maxX);
        if (endX)
        {
            if (dtOnlineGnss())
                paintResets();
            return endX;
        }
    }

    textCoords.x += 8;
    if (present.display_type == DISPLAY_184x88)
    {
        // The colon stays put - the digits drop so the colon's dots bisect them
        textCoords.y += colonTextDrop();
        theDisplay->setCursor(textCoords.x, textCoords.y);
    }

    char printedDigits[4] = "X"; // Matches the !online.gnss case below
    if (dtOnlineGnss())
    {
        uint8_t displayedSiv = siv;
        if (dtInBaseMode() == true)
            displayedSiv = siv;
        else if (dtIsFixed() == false)
            displayedSiv = 0;
        nudgeAndPrintSIV(textCoords, displayedSiv);
        snprintf(printedDigits, sizeof(printedDigits), "%d", displayedSiv);

        paintResets();
    } // End gnss online
    else
    {
        theDisplay->print("X");
    }

    return textCoords.x + printedTextWidth(printedDigits);
}

// Width of text in a big digit set with the given gap between glyphs, 0 if a character isn't in it
uint8_t bigDigitsWidth(const bigDigitFont_t *font, const char *text, uint8_t gap)
{
    uint16_t width = 0;
    for (size_t i = 0; text[i]; i++)
    {
        const bigDigitGlyph_t *glyph = nullptr;
        for (uint8_t g = 0; g < font->glyphCount; g++)
            if (font->glyphs[g].character == text[i])
                glyph = &font->glyphs[g];
        if (glyph == nullptr)
            return 0;
        width += glyph->width + ((i > 0) ? gap : 0);
    }
    return (width > 255) ? 0 : width;
}

// 184x88: print text (digits, '.', ">30m", "N/A") in the largest big digit set that fits between x
// and maxX inclusive, centered on the dot midline of the 10x20 colon printed at colonY. Terminus
// Bold: tries 20 px (3, 2, then 1 px gaps), then 18 px (2, then 1 px gaps). Returns x just past
// the last inked column, or 0 if none fits - the caller then prints in 10x20. The emulator mirrors
// this order (bigtext_fonts.FIRMWARE_FIT).
uint8_t printBigDigits(uint8_t x, uint8_t colonY, const char *text, uint8_t maxX)
{
    static const struct
    {
        const bigDigitFont_t *font;
        uint8_t gap;
    } choices[] = {{&bigDigits20, 3}, {&bigDigits20, 2}, {&bigDigits20, 1}, {&bigDigits18, 2}, {&bigDigits18, 1}};

    for (auto &choice : choices)
    {
        uint8_t width = bigDigitsWidth(choice.font, text, choice.gap);
        if ((width == 0) || ((x + width - 1) > maxX))
            continue;

        // 10x20 colon dots on glyph rows 8-9 and 14-15: midline 11.5 below colonY. Even heights
        // center exactly (20 px: rows 2-21)
        uint8_t top = colonY + ((24 - choice.font->height) / 2);
        for (size_t i = 0; text[i]; i++)
        {
            for (uint8_t g = 0; g < choice.font->glyphCount; g++)
            {
                const bigDigitGlyph_t *glyph = &choice.font->glyphs[g];
                if (glyph->character == text[i])
                {
                    displayBitmap(x, top, glyph->width, choice.font->height, glyph->bitmap);
                    x += glyph->width + choice.gap;
                    break;
                }
            }
        }
        return x - choice.gap;
    }
    return 0;
}

// 184x88: width in pixels of text in a fontStripText.h font (fixed advance, spacing built in)
uint8_t stripTextWidth(const bigDigitFont_t *font, const char *text)
{
    uint16_t width = 0;
    for (size_t i = 0; text[i]; i++)
        for (uint8_t g = 0; g < font->glyphCount; g++)
            if (font->glyphs[g].character == text[i])
            {
                width += font->glyphs[g].width;
                break;
            }
    return (width > 255) ? 255 : width;
}

// 184x88: print capitals, digits, '-' and space in a fontStripText.h font with the cap tops at y.
// whiteOnBlack XORs the glyphs, so they come out white when drawn over a filled black strip.
// Returns x just past the last glyph's advance.
uint8_t printStripText(uint8_t x, uint8_t y, const bigDigitFont_t *font, const char *text, bool whiteOnBlack)
{
    if (whiteOnBlack)
        theDisplay->setDrawMode(grROPXOR, grEpROPXOR);
    for (size_t i = 0; text[i]; i++)
    {
        for (uint8_t g = 0; g < font->glyphCount; g++)
        {
            const bigDigitGlyph_t *glyph = &font->glyphs[g];
            if (glyph->character == text[i])
            {
                displayBitmap(x, y, glyph->width, font->height, glyph->bitmap);
                x += glyph->width;
                break;
            }
        }
    }
    if (whiteOnBlack)
        theDisplay->setDrawMode(grROPCopy, grEpROPCopy);
    return x;
}

// Width in pixels that print() actually covers with the current font. getStringWidth() counts
// only the glyph widths, but the e-paper print() advances one extra (kerning) pixel per
// character, so getStringWidth() comes up one pixel short per character - and a string it says
// fits can still reach the right edge, where print() wraps the rest onto the next line.
uint8_t printedTextWidth(const char *text)
{
    size_t length = strlen(text);
    if (length == 0)
        return 0;
    if (present.display_type == DISPLAY_184x88)
        return theDisplay->getStringWidth(text) + length - 1; // Kerning between characters
    return theDisplay->getStringWidth(text);
}

// 184x88: pixels to drop text below its colon's cursor row so the line between the colon's two
// dots divides the text's height equally. 10x20: dots on glyph rows 8-9 and 14-15 (midline 11.5),
// digits and capitals on rows 3-15 (center 9). 8x16: dots rows 4-10 (midline 7), text rows 1-10.
uint8_t colonTextDrop()
{
    if (theDisplay->getStringWidth("0") == 10) // QW_EP_FONT_10X20
        return 3;
    return 2; // QW_EP_FONT_8X16
}

// 184x88: print text at (x, y) with every ':' on row y and everything else dropped by
// colonTextDrop(). Advances exactly as print() would.
void printColonText(uint8_t x, uint8_t y, const char *text)
{
    const uint8_t pitch = theDisplay->getStringWidth("0") + 1; // print() adds a kerning pixel
    const uint8_t drop = colonTextDrop();
    char character[2] = {0, 0};
    for (size_t i = 0; text[i]; i++)
    {
        character[0] = text[i];
        theDisplay->setCursor(x, (text[i] == ':') ? y : y + drop);
        theDisplay->print(character);
        x += pitch;
    }
}

/*
               111111111122222222223333333333444444444455555555556666
     0123456789012345678901234567890123456789012345678901234567890123
    .----------------------------------------------------------------
  35|
  36|                                                       *******
  37|                                                       *     **
  38|                                                       *      **
  39|                                                       *       *
  40|                                                       * ***** *
  41|                                                       *       *
  42|                                                       * ***** *
  43|                                                       *       *
  44|                                                       * ***** *
  45|                                                       *       *
  46|                                                       *       *
  47|                                                       *********
*/

// Draw log icon
// Turn off icon if log file fails to get bigger
void paintLogging(std::vector<iconPropertyBlinking> *iconList, bool pulse, bool NTP)
{
    // Animate icon to show system running
    static uint8_t loggingIconDisplayed = LOGGING_ICON_STATES - 1;
    loggingIconDisplayed++;                      // Goto next icon
    loggingIconDisplayed %= LOGGING_ICON_STATES; // Wrap

    iconPropertyBlinking prop;
    prop.icon.bitmap = nullptr;
    prop.duty = 0b11111111;

    const iconProperty *testIcon = dtLoggingIcon(); // DisplayTest.ino scenario, if one is active
    if (testIcon != nullptr)
    {
        prop.icon = *testIcon;
    }
    // If any logging is taking place, display the logging icon
    else if (((online.logging == true) && (logIncreasing || ntpLogIncreasing))
        || (present.mosaicMicroSd && logMosaicIncreasing))
    {
        if (NTP)
        {
            prop.icon = LoggingNTPIconProperties.iconDisplay[loggingIconDisplayed][present.display_type];
        }
        else if (loggingType == LOGGING_STANDARD)
        {
            prop.icon = LoggingIconProperties.iconDisplay[loggingIconDisplayed][present.display_type];
        }
        else if (loggingType == LOGGING_PPP)
        {
            prop.icon = LoggingPPPIconProperties.iconDisplay[loggingIconDisplayed][present.display_type];
        }
        else if (loggingType == LOGGING_CUSTOM)
        {
            prop.icon = LoggingCustomIconProperties.iconDisplay[loggingIconDisplayed][present.display_type];
        }
        // Could be LOGGING_UNKNOWN
    }
    else if (pulse)
    {
        prop.icon = PulseIconProperties.iconDisplay[loggingIconDisplayed][present.display_type];
    }

    if (prop.icon.bitmap)
    {
        // Position is already the 2x-correct one - LoggingIconXPos184x88/YPos184x88 (icons.h) are
        // themselves defined for the doubled icon size.
        if (present.display_type == DISPLAY_184x88)
            pushIcon2x(prop);
        else
            iconList->push_back(prop);
    }
}

const paintBaseStats_t paintBaseStats[] = {
    { DISPLAY_64x48, "Mean:", AccuracyIconXPos64x48, AccuracyIconYPos64x48 - 1, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos64x48 + 29, AccuracyIconYPos64x48 - 4, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_128x64, "Mean:", AccuracyIconXPos128x64, AccuracyIconYPos128x64 - 1, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos128x64 + 29, AccuracyIconYPos128x64 - 4, QW_FONT_8X16, QW_EP_FONT_10X20, },
    // 184x88: Mean: over Time: to the right of the 2x base SIV (x=0), in two 10x20 lines
    { DISPLAY_184x88, "Mean:", 64, 25, QW_FONT_8X16, QW_EP_FONT_10X20, 64 + (5 * 11), 25, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_64x48, "Time:", SIVIconXPos64x48 - 2, SIVIconYPos64x48 - 2, QW_FONT_5X7, QW_EP_FONT_10X20, SIVIconXPos64x48 + 28, SIVIconYPos64x48 - 5, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_128x64, "Time:", SIVIconXPos128x64 - 2, SIVIconYPos128x64 - 2, QW_FONT_5X7, QW_EP_FONT_10X20, SIVIconXPos128x64 + 28, SIVIconYPos128x64 - 5, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_184x88, "Time:", 64, 43, QW_FONT_8X16, QW_EP_FONT_10X20, 64 + (5 * 11), 43, QW_FONT_8X16, QW_EP_FONT_10X20, },
    // 128x64 and 184x88 sit the status word on the RTCM row, one space character to its left.
    // Kerned character pitch is 6 px on 128x64 and 11 px on the 184x88 ePaper. The 8 character
    // words do not leave room for a full space on the 184x88, so they start hard left instead.
    { DISPLAY_64x48, "BaseCast", AccuracyIconXPos64x48 + 4, AccuracyIconYPos64x48 - 1, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos64x48 + 29, AccuracyIconYPos64x48 + 2, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_128x64, "BaseCast", SIVIconXPos128x64 - 2 - 6 - 48, SIVIconYPos128x64 - 2, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos128x64 + 29, AccuracyIconYPos128x64 - 4, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_184x88, "BaseCast", AccuracyIconXPos184x88, SIVIconYPos184x88 - 9, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos184x88 + 80, AccuracyIconYPos184x88 - 8, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_64x48, "Casting", AccuracyIconXPos64x48, AccuracyIconYPos64x48 - 1, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos64x48 + 29, AccuracyIconYPos64x48 + 2, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_128x64, "Casting", SIVIconXPos128x64 - 2 - 6 - 42, SIVIconYPos128x64 - 2, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos128x64 + 29, AccuracyIconYPos128x64 - 4, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_184x88, "Casting", SIVIconXPos184x88 - 11 - 77, SIVIconYPos184x88 - 9, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos184x88 + 80, AccuracyIconYPos184x88 - 8, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_64x48, "Xmitting", AccuracyIconXPos64x48, AccuracyIconYPos64x48 - 1, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos64x48 + 29, AccuracyIconYPos64x48 + 2, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_128x64, "Xmitting", SIVIconXPos128x64 - 2 - 6 - 48, SIVIconYPos128x64 - 2, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos128x64 + 29, AccuracyIconYPos128x64 - 4, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_184x88, "Xmitting", AccuracyIconXPos184x88, SIVIconYPos184x88 - 9, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos184x88 + 80, AccuracyIconYPos184x88 - 8, QW_FONT_8X16, QW_EP_FONT_10X20, },
    // 64x48 moves the label up under Xmitting, clear of the broadcast and logging icons
    { DISPLAY_64x48, "RTCM", AccuracyIconXPos64x48, AccuracyIconYPos64x48 + 8, QW_FONT_5X7, QW_EP_FONT_10X20, AccuracyIconXPos64x48, SIVIconYPos64x48 + 1, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_128x64, "RTCM:", SIVIconXPos128x64 - 2, SIVIconYPos128x64 - 2, QW_FONT_5X7, QW_EP_FONT_10X20, SIVIconXPos128x64 + 28, SIVIconYPos128x64 - 5, QW_FONT_8X16, QW_EP_FONT_10X20, },
    { DISPLAY_184x88, "RTCM:", SIVIconXPos184x88, SIVIconYPos184x88 - 9, QW_FONT_5X7, QW_EP_FONT_10X20, SIVIconXPos184x88 + 50, SIVIconYPos184x88 - 9, QW_FONT_8X16, QW_EP_FONT_10X20, },
};

const size_t numPaintBaseStats = sizeof(paintBaseStats) / sizeof(paintBaseStats[0]);

const paintBaseStats_t *getPaintBaseStats(const char *name)
{
    for (size_t i = 0; i < numPaintBaseStats; i++)
    {
        if ((paintBaseStats[i].display_type == present.display_type)
             && (strcmp(name, paintBaseStats[i].name) == 0))
             return &paintBaseStats[i];
    }

    reportFatalError("Illegal call of getPaintBaseStats");
    return nullptr; // Code never reaches this...
}

// Survey in is running. Show 3D Mean and elapsed time.
void paintBaseTempSurveyStarted(std::vector<iconPropertyBlinking> *iconList)
{
    const paintBaseStats_t *baseStats = getPaintBaseStats("Mean:");

    theDisplay->setFont(baseStats->theFont, baseStats->theEpFont);
    theDisplay->setCursor(baseStats->xPos, baseStats->yPos); // x, y
    theDisplay->print(baseStats->name);

    theDisplay->setCursor(baseStats->xPosOfData, baseStats->yPosOfData); // x, y
    theDisplay->setFont(baseStats->theFontOfData, baseStats->theEpFontOfData);
    if (dtSurveyInMeanAccuracy() < 10.0) // Error check
        theDisplay->print(dtSurveyInMeanAccuracy(), 2);
    else
        theDisplay->print(">10");

    baseStats = getPaintBaseStats("Time:");

    // 128x64 shows antenna short / open in place of the base SIV icon (displayBaseSiv())
    if ((dtSupportsAntennaShortOpen() == false) || (present.display_type == DISPLAY_128x64))
    {
        theDisplay->setCursor(baseStats->xPos, baseStats->yPos); // x, y
        theDisplay->setFont(baseStats->theFont, baseStats->theEpFont);
        theDisplay->print(baseStats->name);
    }
    else
    {
        if (dtAntennaShorted())
        {
            paintSIVIcon(iconList, &ShortIconProperties, 0b01010101);
        }
        else if (dtAntennaOpen())
        {
            paintSIVIcon(iconList, &OpenIconProperties, 0b01010101);
        }
        else
        {
            theDisplay->setCursor(baseStats->xPos, baseStats->yPos); // x, y
            theDisplay->setFont(baseStats->theFont, baseStats->theEpFont);
            theDisplay->print(baseStats->name);
        }
    }

    theDisplay->setCursor(baseStats->xPosOfData, baseStats->yPosOfData); // x, y
    theDisplay->setFont(baseStats->theFontOfData, baseStats->theEpFontOfData);
    if (dtSurveyInObservationTime() < 1000) // Error check
        theDisplay->print(dtSurveyInObservationTime());
    else
        theDisplay->print("0");
}

// Given text, a position, and kerning, print text to display
// This is helpful for squishing or stretching a string to appropriately fill the display
void printTextwithKerning(const char *newText, uint8_t xPos, uint8_t yPos, uint8_t kerning)
{
    for (int x = 0; x < strlen(newText); x++)
    {
        theDisplay->setCursor(xPos, yPos);
        theDisplay->print(newText[x]);
        xPos += kerning;
    }
}

// Print the RTCM label. Only the 64x48 kerns it to fit on the row under Xmitting.
void printRtcmLabel(const paintBaseStats_t *baseStats)
{
    if (present.display_type == DISPLAY_64x48)
        printTextAt(baseStats->name, baseStats->xPos, baseStats->yPos, baseStats->theFont, baseStats->theEpFont, 1);
    else
    {
        theDisplay->setCursor(baseStats->xPos, baseStats->yPos); // x, y
        theDisplay->setFont(baseStats->theFont, baseStats->theEpFont);
        theDisplay->print(baseStats->name);
    }
}

// Show transmission of RTCM correction data packets to NTRIP caster.
// sivEndX (184x88 only): x just past the base SIV text, from displayBaseSiv() - the merged status
// line below centers itself in the room to the right of it (rule 4). Unused on 64x48/128x64.
void paintRTCM(std::vector<iconPropertyBlinking> *iconList, uint8_t sivEndX)
{
    // Determine if the NTRIP Server is casting
    bool casting = dtNtripCasting();

    if (present.display_type == DISPLAY_184x88)
    {
        // No separate "RTCM:" label - the status word and the count are one string
        // ("Cast:123" / "Xmit:123" / "BaseCast:123"), on the same row as the SIV text instead of
        // its own line (rules 3-4). paintBaseTempSurveyStarted()'s Mean:/Time: display is separate
        // and untouched.
        if (dtSupportsAntennaShortOpen() && dtAntennaShorted())
        {
            paintSIVIcon(iconList, &ShortIconProperties, 0b01010101);
            return; // Matches the old behavior: the antenna warning icon takes this text's place
        }
        if (dtSupportsAntennaShortOpen() && dtAntennaOpen())
        {
            paintSIVIcon(iconList, &OpenIconProperties, 0b01010101);
            return;
        }

        const char *prefix;
        if (dtBaseCasterOverride() == true)
            prefix = "B-Cast"; // Shortened from BaseCast so it fits in 10x20
        else if (casting)
            prefix = "Cast";
        else
            prefix = "Xmit";

        char statusText[16];
        snprintf(statusText, sizeof(statusText), "%s:%lu", prefix, (unsigned long)dtRtcmPacketsSent());

        // Try 10x20 (matches the SIV count next to it) first; fall back to 8x16 only if it doesn't
        // fit in the room to the right of the SIV text (rule 3 - shrink the font before letting
        // text overlap or wrap).
        theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20);
        uint8_t textWidth = printedTextWidth(statusText);
        // Same row as the base SIV colon (paintSIVText(): SIVIconYPos184x88 + 1 - 2), so the two
        // colons line up
        uint8_t yPos = SIVIconYPos184x88 - 1;
        if ((sivEndX + textWidth) > theDisplay->getWidth())
        {
            theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16);
            textWidth = printedTextWidth(statusText);
            yPos += 4; // 8x16 colon dot midline (row 7) onto the 10x20 one (row 11.5)
        }

        uint8_t zoneWidth = theDisplay->getWidth() - sivEndX;
        uint8_t xPos = sivEndX + ((zoneWidth > textWidth) ? ((zoneWidth - textWidth) / 2) : 0);

        printColonText(xPos, yPos, statusText);
        paintResets();
        return;
    }

    // 64x48 / 128x64: unchanged two-line label + count layout.
    const paintBaseStats_t *baseStats;

    if (settings.baseCasterOverride == true)
    {
        baseStats = getPaintBaseStats("BaseCast");
        printTextAt(baseStats->name, baseStats->xPos, baseStats->yPos, baseStats->theFont, baseStats->theEpFont, 1); // text, y, font type, kerning
    }
    else if (casting)
    {
        baseStats = getPaintBaseStats("Casting");
        printTextAt(baseStats->name, baseStats->xPos, baseStats->yPos, baseStats->theFont, baseStats->theEpFont, 1); // text, y, font type, kerning
    }
    else
    {
        baseStats = getPaintBaseStats("Xmitting");
        printTextAt(baseStats->name, baseStats->xPos, baseStats->yPos, baseStats->theFont, baseStats->theEpFont, 1); // text, y, font type, kerning
    }

    baseStats = getPaintBaseStats((present.display_type == DISPLAY_64x48) ? "RTCM" : "RTCM:");

    // 128x64 shows antenna short / open in place of the base SIV icon (displayBaseSiv())
    if ((gnss->supportsAntennaShortOpen() == false) || (present.display_type == DISPLAY_128x64))
    {
        printRtcmLabel(baseStats);
    }
    else
    {
        if (gnss->isAntennaShorted())
        {
            paintSIVIcon(iconList, &ShortIconProperties, 0b01010101);
        }
        else if (gnss->isAntennaOpen())
        {
            paintSIVIcon(iconList, &OpenIconProperties, 0b01010101);
        }
        else
        {
            printRtcmLabel(baseStats);
        }
    }

    // 64x48 left justifies the count, 128x64 shuffles it right of the colon
    uint8_t xAdjust = 0;
    if (present.display_type == DISPLAY_128x64)
        xAdjust = 2;

    if (rtcmPacketsSent < 100)
        // x, y - Give space for two digits
        theDisplay->setCursor(baseStats->xPosOfData + xAdjust, baseStats->yPosOfData);
    else
        // x, y - Push towards colon to make room for log icon
        theDisplay->setCursor(baseStats->xPosOfData, baseStats->yPosOfData);

    theDisplay->setFont(baseStats->theFontOfData, baseStats->theEpFontOfData);  // Set font
    theDisplay->print(rtcmPacketsSent); // rtcmPacketsSent is controlled in processRTCM()

    paintResets();
}

// Show connecting to NTRIP caster service.
// Note: NOT USED. TODO: if this is used, the text position needs to be changed for 128x64
void paintConnectingToNtripCaster()
{
    int yPos = 18;
    printTextCenter("Caster", yPos, QW_FONT_8X16, QW_EP_FONT_8X16, 1, false); // text, y, font type, kerning, inverted

    int textX = 3;
    int textY = 33;
    int textKerning = 6;
    theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16);

    printTextwithKerning("Connecting", textX, textY, textKerning);
}

// Shuttle through IP address
void paintIPAddress()
{
    char ipAddress[16];
    snprintf(ipAddress, sizeof(ipAddress), "%s",
#ifdef COMPILE_ETHERNET
             ETH.localIP().toString().c_str());
#else  // COMPILE_ETHERNET
             "0.0.0.0");
#endif // COMPILE_ETHERNET

    theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7); // Set font to smallest
    theDisplay->setCursor(0, 3);

    // If we can print the full IP address without shuttling
    if (strlen(ipAddress) <= 7)
    {
        theDisplay->print(ipAddress);
    }
    else
    {
        // Print as many characters as we can. Shuttle back and forth to display all.
        static int startPos = 0;
        char printThis[7 + 1];
        int extras = strlen(ipAddress) - 7;
        int shuttle[(2 * extras) + 2]; // Wait for a double state at each end
        shuttle[0] = 0;
        int x;
        for (x = 0; x <= extras; x++)
            shuttle[x + 1] = x;
        shuttle[extras + 2] = extras;
        x += 2;
        for (int y = extras - 1; y > 0; y--)
            shuttle[x++] = y;
        if (startPos >= (2 * extras) + 2)
            startPos = 0;
        snprintf(printThis, sizeof(printThis), &ipAddress[shuttle[startPos]]);
        startPos++;
        theDisplay->print(printThis);
    }
}

// Print text at (xPos,yPos), statically if it fits within maxWidthPixels. Otherwise slowly
// shuttle a maxWidthPixels-wide window back and forth through the text so all of it is visible.
void printFittedText(const char *text, uint8_t xPos, uint8_t yPos, uint8_t charWidthPixels, uint8_t maxWidthPixels)
{
    int maxChars = maxWidthPixels / charWidthPixels;
    if (maxChars < 1)
        maxChars = 1;

    int textLen = strlen(text);

    theDisplay->setCursor(xPos, yPos);

    // Fits - print it statically
    if (textLen <= maxChars)
    {
        theDisplay->print(text);
        return;
    }

    // Too long to fit - slowly shuttle a maxChars-wide window back and forth through the text
    static uint32_t lastShuttleUpdateMs = 0;
    static int startPos = 0;
    const uint32_t shuttleIntervalMs = 400; // Slow scroll

    int extras = textLen - maxChars;
    int shuttleLen = (2 * extras) + 2; // Wait for a double state at each end

    if (millis() - lastShuttleUpdateMs >= shuttleIntervalMs)
    {
        lastShuttleUpdateMs = millis();
        startPos++;
        if (startPos >= shuttleLen)
            startPos = 0;
    }

    int shuttle[shuttleLen];
    shuttle[0] = 0;
    int x;
    for (x = 0; x <= extras; x++)
        shuttle[x + 1] = x;
    shuttle[extras + 2] = extras;
    x += 2;
    for (int y = extras - 1; y > 0; y--)
        shuttle[x++] = y;

    char printThis[maxChars + 1];
    snprintf(printThis, maxChars + 1, "%s", &text[shuttle[startPos]]);
    theDisplay->print(printThis);
}

void displayFullIPAddress(std::vector<iconPropertyBlinking> *iconList) // Bottom left - 128x64 only
{
    static IPAddress ipAddress;
    NetPriority_t priority;

    // Reserve room for any active base broadcast icons - only the space left over is available
    // for the IP address, which shuttles into view if it doesn't fit
    if (present.display_type == DISPLAY_128x64)
    {
        char myAddress[16];

        if (networkHasInternet() || wifiSoftApRunning)
        {
            // Reduce calls to networkGetIpAddress
            priority = networkGetPriority();
            if (priority != networkPriorityForDisplay)
            {
                networkPriorityForDisplay = priority;
                ipAddress = networkGetIpAddress();
            }

            // Display the IP address when it is available
            if (ipAddress != IPAddress((uint32_t)0))
            {
                snprintf(myAddress, sizeof(myAddress), "%s", ipAddress.toString().c_str());

                theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7); // Set font to smallest
                uint16_t iconZoneWidth = baseBroadcastIconsTotalWidth();
                uint8_t maxWidthPixels =
                    (LoggingIconXPos128x64 > iconZoneWidth) ? (LoggingIconXPos128x64 - iconZoneWidth) : 0;
                printFittedText(myAddress, 0, 55, 6, maxWidthPixels); // 6 pixels per character
            }
        }
    }
    else if (present.display_type == DISPLAY_184x88)
    {
        char myAddress[16];
        bool haveAddress = false;

        if (dtActive())
            haveAddress = dtIpAddress(myAddress, sizeof(myAddress)); // DisplayTest.ino scenario
        else if (networkHasInternet() || wifiSoftApRunning)
        {
            // Reduce calls to networkGetIpAddress
            priority = networkGetPriority();
            if (priority != networkPriorityForDisplay)
            {
                networkPriorityForDisplay = priority;
                ipAddress = networkGetIpAddress();
            }

            // Display the IP address when it is available
            if (ipAddress != IPAddress((uint32_t)0))
            {
                snprintf(myAddress, sizeof(myAddress), "%s", ipAddress.toString().c_str());
                haveAddress = true;
            }
        }

        if (haveAddress)
        {
            theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20);
            // Reserve room for whichever icon zone actually applies - base broadcast icons
            // (base mode) or the correction-source icon (rover mode). Only one is ever
            // non-zero. Previously only the base case was reserved, so a rover's correction
            // icon (e.g. the NTRIP client icon) could get overdrawn by the IP address.
            uint16_t iconZoneWidth = baseBroadcastIconsTotalWidth() + correctionIconTotalWidth();
            uint8_t maxWidthPixels =
                (LoggingIconXPos184x88 > iconZoneWidth) ? (LoggingIconXPos184x88 - iconZoneWidth) : 0;
            // 11 pixels per character: the QW_EP_FONT_10X20 print() pitch (10 + 1 kerning),
            // not the 8x16 OLED companion font's width - the epaper font is what's actually
            // measured here since present.display_type == DISPLAY_184x88. At the old value of
            // 8, printFittedText() overestimated how many characters fit and never shuttled a
            // long IP address, letting it run into the icons to its right.
            printFittedText(myAddress, 0, 68, 11, maxWidthPixels);
        }
    }
}

// Returns the printed width in pixels, so setRadioIcons() can pack the top-row icons immediately
// after it (epaper_update.md Section 9/11 rule 1).
// Inked column range of a native-size bitmap: firstColumn..lastColumn inclusive.
// Returns false if the bitmap is blank.
bool iconInkColumns(const iconProperty &icon, uint8_t &firstColumn, uint8_t &lastColumn)
{
    const uint8_t *bitmap = (const uint8_t *)icon.bitmap;
    uint8_t rowBytes = (icon.height + 7) / 8;
    bool found = false;
    for (uint8_t col = 0; col < icon.width; col++)
    {
        for (uint8_t rowByte = 0; rowByte < rowBytes; rowByte++)
        {
            if (bitmap[col + (rowByte * icon.width)])
            {
                if (!found)
                    firstColumn = col;
                lastColumn = col;
                found = true;
                break;
            }
        }
    }
    return found;
}

// 184x88 top row: lay out iconPropertyList2x[firstIcon..endIcon) left to right starting at startX,
// butting each icon's inked columns gap pixels from the previous icon's. Icons queued at the same
// x (the up and down arrows) share one slot. When apply is false, only measures. Returns the x
// just past the last inked column.
int16_t packTopRowIcons(size_t firstIcon, size_t endIcon, int16_t startX, uint8_t gap, bool apply)
{
    int16_t inkX = startX;
    int16_t inkEndX = startX;
    size_t i = firstIcon;
    while (i < endIcon)
    {
        // Find the icons in this slot, and the slot's combined ink extent at 2x
        size_t slotEnd = i;
        uint8_t slotX = iconPropertyList2x[i].icon.xPos;
        int16_t slotFirst = 255;
        int16_t slotLast = -1;
        while ((slotEnd < endIcon) && (iconPropertyList2x[slotEnd].icon.xPos == slotX))
        {
            uint8_t first;
            uint8_t last;
            if (iconInkColumns(iconPropertyList2x[slotEnd].icon, first, last))
            {
                if ((2 * first) < slotFirst)
                    slotFirst = 2 * first;
                if (((2 * last) + 1) > slotLast)
                    slotLast = (2 * last) + 1;
            }
            slotEnd++;
        }
        if (slotLast < 0) // Blank bitmap(s) - take up no room
        {
            slotFirst = 0;
            slotLast = -1;
        }

        int16_t xPos = inkX - slotFirst;
        if (apply)
            for (size_t j = i; j < slotEnd; j++)
                iconPropertyList2x[j].icon.xPos = xPos;
        inkEndX = xPos + slotLast + 1;
        inkX = inkEndX + gap;
        i = slotEnd;
    }
    return inkEndX;
}

// Smallest width paintSerial6digit() can print the serial number at
uint8_t serialNumberMinWidth()
{
    char shortSerial[5];
    snprintf(shortSerial, sizeof(shortSerial), "%.4s", serialNumber);
    theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16);
    return printedTextWidth(shortSerial);
}

// Print the serial number in the top left corner, as large as fits in maxWidth pixels.
// Returns the width printed. (epaper_update.md Section 11, rule 2)
//   1. All six digits, 10x20 - unless BT is connected, whose icon stands in for the last two
//   2. First four digits, 10x20
//   3. First four digits, 8x16 - printed even if it still doesn't fit
uint8_t paintSerial6digit(uint8_t maxWidth) // 184x88 e-paper only
{
    char shortSerial[5];
    snprintf(shortSerial, sizeof(shortSerial), "%.4s", serialNumber);

    theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_10X20);
    const char *text = serialNumber;
    uint8_t yPos = 2; // Centered on the 2x icons, set from hardware photos
    if (dtBtConnected() || (printedTextWidth(serialNumber) > maxWidth))
    {
        text = shortSerial;
        if (printedTextWidth(shortSerial) > maxWidth)
        {
            theDisplay->setFont(QW_FONT_8X16, QW_EP_FONT_8X16);
            yPos = 6; // Keep the smaller text centered on the 2x icons
        }
    }

    theDisplay->setCursor(0, yPos);
    theDisplay->print(text);
    return printedTextWidth(text);
}
void paintMACAddress4digit(uint8_t xPos, uint8_t yPos)
{
    char macAddress[5];
    const uint8_t *rtkMacAddress = networkGetMacAddress();

    // Print four characters of MAC
    snprintf(macAddress, sizeof(macAddress), "%02X%02X", rtkMacAddress[4], rtkMacAddress[5]);
    theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7); // Set font to smallest
    theDisplay->setCursor(xPos, yPos);
    theDisplay->print(macAddress);
}
void paintMACAddress2digit(uint8_t xPos, uint8_t yPos)
{
    char macAddress[5];
    const uint8_t *rtkMacAddress = networkGetMacAddress();

    // Print only last two digits of MAC
    snprintf(macAddress, sizeof(macAddress), "%02X", rtkMacAddress[5]);
    theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7); // Set font to smallest
    theDisplay->setCursor(xPos, yPos);
    theDisplay->print(macAddress);
}

void displayBaseStart(uint16_t displayTime)
{
    if (settings.baseCasterOverride == true)
        displayMessage("BaseCast\n ", displayTime); // Two lines, empty 2nd line
    else
        displayMessage("Base\n ", displayTime); // Two lines, empty 2nd line
}

void displayBaseSuccess(uint16_t displayTime)
{
    if (present.display_type == DISPLAY_184x88)
        return; // e-paper: STARTING stays up until the status screen
    if (settings.baseCasterOverride == true)
        displayMessage("BaseCast Started", displayTime);
    else
        displayMessage("Base Started", displayTime);
}

void displayBaseFail(uint16_t displayTime)
{
    if (settings.baseCasterOverride == true)
        displayMessage("BaseCast Failed", displayTime);
    else
        displayMessage("Base Failed", displayTime);
}

void displayGNSSFail(uint16_t displayTime)
{
    displayMessage("GNSS Failed", displayTime);
}

void displayGNSSAutodetect(uint16_t displayTime)
{
    displayMessage("Autodetecting GNSS", displayTime);
}
void displayGNSSAutodetectFailed(uint16_t displayTime)
{
    displayMessage("Autodetect Failed", displayTime);
}

void displayTiltAutodetect(uint16_t displayTime)
{
    displayMessage("Autodetecting Tilt", displayTime);
}
void displayTiltNotDetected(uint16_t displayTime)
{
    displayMessage("No Tilt", displayTime);
}

// Show a message and keep it up for displayTime milliseconds without blocking
void displayMessageHold(const char *message, uint16_t displayTime)
{
    displayMessage(message, 0);
    displayHoldStartMsec = millis();
    displayHoldMsec = displayTime;
}

void displayNoNetwork(uint16_t displayTime)
{
    displayMessage("No Network", displayTime);
}

void displayNoSSIDs(uint16_t displayTime)
{
    displayMessageHold("No SSIDs", displayTime);
}

void displayAccountExpired(uint16_t displayTime)
{
    displayMessage("Account Expired", displayTime);
}

void displayNotListed(uint16_t displayTime)
{
    displayMessage("Not Listed", displayTime);
}

void displayAlreadyRegistered(uint16_t displayTime)
{
    displayMessage("Already Register", displayTime);
}

void displayUpdateZEDF9P(uint16_t displayTime)
{
    displayMessage("Update ZED-F9P", displayTime);
}

void displayUpdateZEDF9R(uint16_t displayTime)
{
    displayMessage("Update ZED-F9R", displayTime);
}

void displayRoverStart(uint16_t displayTime)
{
    displayMessage("Rover\n ", displayTime); // Two lines, empty 2nd line
}

void displayNoRingBuffer(uint16_t displayTime)
{
    displayMessage("Fix GNSS\nHandler\nBuffer Sz", displayTime);
}

void displayRoverSuccess(uint16_t displayTime)
{
    if (present.display_type == DISPLAY_184x88)
        return; // e-paper: STARTING stays up until the status screen
    displayMessage("Rover Started", displayTime);
}

void displayRoverFail(uint16_t displayTime)
{
    displayMessage("Rover Failed", displayTime);
}

// When user enters serial config menu the display will freeze so show splash while config happens
void displaySerialConfig()
{
    displayMessage("Serial Config", 0);
}

// When user does a factory reset, let us know
void displaySystemReset()
{
    displayMessage("Factory Reset", 0);
}

void displaySurveyStart(uint16_t displayTime)
{
    displayMessage("Survey\n ", displayTime); // Two lines, empty 2nd line
}

void displaySurveyStarted(uint16_t displayTime)
{
    if (present.display_type == DISPLAY_184x88)
        return; // e-paper: the status screen's SURVEY-IN strip shows the survey has started
    displayMessage("Survey Started", displayTime);
}

// If the SD card is detected but is not formatted correctly, display warning
void displaySDFail(uint16_t displayTime)
{
    displayMessage("Format\nSD Card", displayTime);
}

// Push to the 2x queue on 184x88 e-paper, the normal 1x queue everywhere else (OLEDs). Shared by
// the WiFi icon helpers below, which are called from all three display types.
void pushRadioIcon(std::vector<iconPropertyBlinking> *iconList, iconPropertyBlinking prop)
{
    if (present.display_type == DISPLAY_184x88)
        pushIcon2x(prop);
    else
        iconList->push_back(prop);
}

// Display the full WiFi icon
// Display the WiFi icon while not connected: step through the arcs while the station connects,
// otherwise blink the full icon
void displayWiFiNotOnlineIcon(std::vector<iconPropertyBlinking> *iconList, iconPropertyBlinking prop, uint8_t position,
                              uint8_t blinkDutyCycle)
{
#ifdef COMPILE_WIFI
    if (wifiStationConnecting())
    {
        static uint8_t step;
        step = (step + 1) % 4;
        prop.duty = 0b11111111;
        prop.icon = *wifiIconTable[position][step];
        pushRadioIcon(iconList, prop);
        return;
    }
#endif // COMPILE_WIFI
    displayWiFiFullIcon(iconList, prop, position, blinkDutyCycle);
}

void displayWiFiFullIcon(std::vector<iconPropertyBlinking> *iconList, iconPropertyBlinking prop, uint8_t position,
                         uint8_t dutyCycle)
{
    prop.duty = dutyCycle;
    prop.icon = *wifiIconTable[position][3];
    pushRadioIcon(iconList, prop);
}

// Display the not connected WiFi icon
void displayWiFiNotConnectedIcon(std::vector<iconPropertyBlinking> *iconList, iconPropertyBlinking prop, uint8_t position,
                                 uint8_t dutyCycle)
{
    prop.duty = dutyCycle;
    prop.icon = *wifiIconTable[position][4];
    pushRadioIcon(iconList, prop);
}

// Display the WiFi icon based upon RSSI value
void displayWiFiIcon(std::vector<iconPropertyBlinking> *iconList, iconPropertyBlinking prop, uint8_t position,
                     uint8_t dutyCycle)
{
    int wifiRSSI = dtWifiRssi(); // Real RSSI, or a DisplayTest.ino scenario

    prop.duty = dutyCycle;
    // Based on RSSI, select icon
    if (wifiRSSI >= -40)
        prop.icon = *wifiIconTable[position][3];
    else if (wifiRSSI >= -60)
        prop.icon = *wifiIconTable[position][2];
    else if (wifiRSSI >= -80)
        prop.icon = *wifiIconTable[position][1];
    else
        prop.icon = *wifiIconTable[position][0];
    pushRadioIcon(iconList, prop);
}

// Draw a frame at outside edge
void drawFrame()
{
    // Init and draw box at edge to see screen alignment
    int xMax = theDisplay->getWidth() - 1;
    int yMax = theDisplay->getHeight() - 1;
    theDisplay->line(0, 0, xMax, 0);       // Top
    theDisplay->line(0, 0, 0, yMax);       // Left
    theDisplay->line(0, yMax, xMax, yMax); // Bottom
    theDisplay->line(xMax, 0, xMax, yMax); // Right
}

void displayForcedFirmwareUpdate()
{
    displayMessage("Forced Update", 0);
}

void displayFirmwareStartUpdate(const char * subsystemName)
{
    char temp[32];
    snprintf(temp, sizeof(temp), "Updating\n%s\nFirmware", subsystemName);
    displayMessage(temp, 100); // Push internal buffer to display
}

void displayFirmwareUpdateProgress(const char * subsystemName, int percentComplete)
{
    char temp[50];
    if (present.display_type == DISPLAY_64x48)
    {
        snprintf(temp, sizeof(temp), "%s\nUpdate\n%d%%", subsystemName, percentComplete);
        displayMessage(temp, 100); // Push internal buffer to display
    }
    else if (online.display == true)
    {
        theDisplay->erase();

        // Title in 8x16, percentage one size down from the 48 pixel number font:
        // 8x16 on the OLED, 10x20 on the e-paper. Center the pair vertically.
        const int titleHeight = 16;
        const int gap = 4;
        int numberHeight = (present.display_type == DISPLAY_184x88) ? 20 : 16;
        int yPos = (theDisplay->getHeight() - (titleHeight + gap + numberHeight)) / 2;
        if (yPos < 0)
            yPos = 0;

        snprintf(temp, sizeof(temp), "%s FW", subsystemName);
        printTextCenter(temp, yPos, QW_FONT_8X16, QW_EP_FONT_8X16, 1, false); // text, y, font type, kerning, inverted

        yPos += titleHeight + gap;
        snprintf(temp, sizeof(temp), "%d%%", percentComplete);
        printTextCenter(temp, yPos, QW_FONT_8X16, QW_EP_FONT_10X20, 1, false); // text, y, font type, kerning, inverted

        theDisplay->displayMessage(); // Push internal buffer to display
    }
}

void displayFirmwareUpdateProgress(int percentComplete)
{
    displayFirmwareUpdateProgress("System", percentComplete);
}

void displayEventMarked(uint16_t displayTime)
{
    displayMessage("Event Marked", displayTime);
}

// Print the error message every 15 seconds
void displayHalt()
{
    if (online.display)
    {
        theDisplay->erase(); // Clear the display's internal buffer
        int yPos = (theDisplay->getHeight() - 16) / 2;
        QwiicFont *font = (theDisplay->getWidth() > 64) ? (QwiicFont *)&QW_FONT_31X48 : (QwiicFont *)&QW_FONT_8X16;
        printTextCenter("Halt", yPos, *font, QW_EP_FONT_31X48, 1, false); // text, y, font type, kerning, inverted
        theDisplay->displayMessage(); // Push internal buffer to display
    }
}

void displayNoLogging(uint16_t displayTime)
{
    displayMessage("No Logging", displayTime);
}

void displayMarked(uint16_t displayTime)
{
    displayMessage("Marked", displayTime);
}

void displayMarkFailure(uint16_t displayTime)
{
    displayMessage("Mark Failure", displayTime);
}

void displayNotMarked(uint16_t displayTime)
{
    displayMessage("Not Marked", displayTime);
}

// Show 'Loading Home2' profile identified
// Profiles may not be sequential (user might have empty profile #2, but filled #3) so we load the profile unit, not the
// number
void paintProfile(uint8_t profileUnit)
{
    char profileMessage[20]; //'Loading HomeStar' max of ~18 chars

    char profileName[8 + 1];
    if (getProfileNameFromUnit(profileUnit, profileName, sizeof(profileName)) ==
        true) // Load the profile name, limited to 8 chars
    {
        // Lookup profileNumber based on unit.
        // getProfileNumberFromUnit should not fail (return -1), because we have already called getProfileNameFromUnit.
        int8_t profileNumber = getProfileNumberFromUnit(profileUnit);

        if (profileNumber >= 0)
        {
            gnssConfigureDefaults(); // Set all bits in the request bitfield to cause the GNSS receiver to go through a
                                     // full (re)configuration
            recordSystemSettings(); // Before switching, we need to record the current settings to LittleFS and SD

            recordProfileNumber(
                (uint8_t)profileNumber); // Update internal settings with user's choice, mark unit for config update

            log_d("Going to profile number %d from unit %d, name '%s'", profileNumber, profileUnit, profileName);

            snprintf(profileMessage, sizeof(profileMessage), "Loading %s", profileName);
            displayMessage(profileMessage, 2000);
            ESP.restart(); // Profiles require full restart to take effect
        }
    }

    log_d("Cannot go to profileUnit %d. No profile name / number. Restarting...", profileUnit);
    snprintf(profileMessage, sizeof(profileMessage), "Invalid profile%d", profileUnit);
    displayMessage(profileMessage, 2000);
    ESP.restart(); // Something bad happened. Restart...
}

// Build the profile label shown in setup and mark profiles with '-' and active with '>'.
void printProfileName(const setupButton *button, char *displayName, size_t displayNameLength)
{
    if ((button == nullptr) || (displayName == nullptr) || (displayNameLength == 0))
        return;

    displayName[0] = '\0';

    if (button->newState == STATE_PROFILE)
    {
        int profile = getProfileNumberFromUnit(button->newProfile);

        if ((profile >= 0) && (profile == profileNumber))
            snprintf(displayName, displayNameLength, ">%s", button->name); // Prefix active profile with marker
        else
            snprintf(displayName, displayNameLength, "-%s", button->name); // Prefix profile with marker
    }
    else
    {
        strncpy(displayName, button->name, displayNameLength - 1);
        displayName[displayNameLength - 1] = '\0';
    }
}

// Show different menu 'buttons'.
// The first button is always highlighted, ready for selection. The user needs to double tap it to select it
void paintDisplaySetup()
{
    constructSetupDisplay(&setupButtons); // Construct the vector (linked list) of buttons

    if (present.display_type == DISPLAY_184x88)
    {
        epPaintSetupMenu(&setupButtons, setupSelectedButton); // DisplayEPaper.ino
        return;
    }

    // For the 8X16 font, only the 'top' 12 rows are used
    // The 184x88 menu looks much better in the 10x20 font, so limit the buttons to 4 (same as 64x48)
    uint8_t maxButtons = (present.display_type == DISPLAY_128x64) ? 5 : 4;

    uint8_t printedButtons = 0;

    uint8_t thisIsButton = 0;

    // For the 8X16 font, only the 'top' 12 rows are used
    uint8_t yinc = present.display_type == DISPLAY_184x88 ? 20 : 12;

    int charWidth = present.display_type == DISPLAY_184x88 ? 10 : 8;

    for (auto it = setupButtons.begin(); it != setupButtons.end(); it = std::next(it))
    {
        if (thisIsButton >=
            setupSelectedButton) // Should we display this button based on the global setupSelectedButton?
        {
            if (printedButtons < maxButtons) // Do we have room to display it?
            {
                int nameWidth = present.display_type == DISPLAY_128x64 ? 17 :
                                present.display_type == DISPLAY_184x88 ? 18 : 9;
                char buttonName[nameWidth] = {0};
                printProfileName(&(*it), buttonName, sizeof(buttonName));
                if ((*it).newState == STATE_PROFILE)
                {
                    uint8_t yPos = yinc * printedButtons;
                    printTextAt(buttonName, 1, yPos, QW_FONT_8X16, QW_EP_FONT_10X20, 1);

                    if (printedButtons == 0)
                    {
                        int textPixelWidth = strlen(buttonName) * charWidth;
                        int xBoxWidth = textPixelWidth + charWidth + 1;
                        if (xBoxWidth > theDisplay->getWidth())
                            xBoxWidth = theDisplay->getWidth();

                        theDisplay->rectangleFill(0, yPos, xBoxWidth, yinc, 1); // Match printTextCenter 8x16 highlight height
                    }
                }
                else
                {
                    printTextCenter(buttonName, yinc * printedButtons, QW_FONT_8X16, QW_EP_FONT_10X20, 1, printedButtons == 0);
                }
                printedButtons++;
            }
        }

        thisIsButton++;
    }

    // If we printed less than maxButtons, print more.
    // This causes Base to be printed below Exit, indicating you can "go round again".
    // I think that's what we want?
    // If not, we could comment this and leave the display blank below Exit.
    while (printedButtons < maxButtons)
    {
        for (auto it = setupButtons.begin(); it != setupButtons.end(); it = std::next(it))
        {
            if (printedButtons < maxButtons) // Do we have room to display it?
            {
                int nameWidth = present.display_type == DISPLAY_128x64 ? 17 :
                                present.display_type == DISPLAY_184x88 ? 18 : 9;
                char buttonName[nameWidth] = {0};
                printProfileName(&(*it), buttonName, sizeof(buttonName));
                if ((*it).newState == STATE_PROFILE)
                {
                    uint8_t yPos = yinc * printedButtons;
                    printTextAt(buttonName, 1, yPos, QW_FONT_8X16, QW_EP_FONT_10X20, 1);

                    if (printedButtons == 0)
                    {
                        int textPixelWidth = strlen(buttonName) * charWidth;
                        int xBoxWidth = textPixelWidth + charWidth + 1;
                        if (xBoxWidth > theDisplay->getWidth())
                            xBoxWidth = theDisplay->getWidth();

                        theDisplay->rectangleFill(0, yPos, xBoxWidth, yinc, 1); // Match printTextCenter 8x16 highlight height
                    }
                }
                else
                {
                    printTextCenter(buttonName, yinc * printedButtons, QW_FONT_8X16, QW_EP_FONT_10X20, 1, printedButtons == 0);
                }
                printedButtons++;
            }

            if (printedButtons == maxButtons)
                break;
        }
    }
}

// Given text, and location, print text center of the screen.
// In a perfect world, this would work correctly with all fonts.
// But, in reality, it is hardwired for 5X7, 8X16 and 10X20...
void printTextCenter(const char *text, uint8_t yPos, QwiicFont &fontType, QwiicEpFont &fontEpType,
                     uint8_t kerning, bool highlight) // text, y, font type, kearning, inverted
{
    theDisplay->setFont(fontType, fontEpType);
    theDisplay->setDrawMode(grROPXOR, grEpROPXOR);

    // For the 8X16 font, only the 'top' 12 rows are used
    uint8_t boxHeight = fontType.height == 16 ? 12 : 7; // 8X16 vs. 5X7

    uint8_t fontWidth = fontType.width;
    if (present.display_type == DISPLAY_184x88)
    {
        fontWidth = fontEpType.width;
        if (fontEpType.height == 20)
            boxHeight = 20;
    }
    if (fontWidth == 8)
        fontWidth = 7; // 8x16, but widest character is only 7 pixels.

    uint8_t textPixelWidth = strlen(text) * (fontWidth + kerning);

    // E.g.:
    // 8 chars in the 8X16 font, with kerning 1
    // ((strlen(text) * (fontWidth + kerning)) / 2) = 32
    // (theDisplay->getWidth() / 2) = 32
    // xStart = 0
    // But that looks rubbish if highlight is true
    int xStart = ((int)(theDisplay->getWidth() / 2)) - ((int)(textPixelWidth / 2));
    if (xStart < 0)
        xStart = 0;

    // So, add a gap of 1 pixel if highlight is true and xStart is zero
    if (highlight && (xStart == 0))
        xStart = 1;

    uint8_t xPos = xStart;
    for (int x = 0; x < strlen(text); x++)
    {
        theDisplay->setCursor(xPos, yPos);
        theDisplay->print(text[x]);
        xPos += fontWidth + kerning;
    }

    if (highlight) // Draw a box, inverted over text
    {
        // Error check
        int xBoxStart = xStart - 5;
        int xBoxWidth = textPixelWidth + 9;
        if (xBoxStart < 0)
        {
            xBoxWidth += xBoxStart * 2; // Shrink the width by twice the excess
            xBoxStart = 0;
        }
        if ((xBoxStart + xBoxWidth) > theDisplay->getWidth())
            xBoxWidth = theDisplay->getWidth() - xBoxStart;

        theDisplay->rectangleFill(xBoxStart, yPos, xBoxWidth, boxHeight, 1); // x, y, width, height, color
    }
}

// Given text, and location, print text to the screen
void printTextAt(const char *text, uint8_t xPos, uint8_t yPos, QwiicFont &fontType, QwiicEpFont &fontEpType,
                 uint8_t kerning) // text, x, y, font type, kearning, inverted
{
    theDisplay->setFont(fontType, fontEpType);
    theDisplay->setDrawMode(grROPXOR, grEpROPXOR);

    uint8_t fontWidth = fontType.width;
    if (present.display_type == DISPLAY_184x88)
        fontWidth = fontEpType.width;

    if (fontWidth == 8)
        fontWidth = 7; // 8x16, but widest character is only 7 pixels.

    for (int x = 0; x < strlen(text); x++)
    {
        theDisplay->setCursor(xPos, yPos);
        theDisplay->print(text[x]);
        xPos += fontWidth + kerning;
    }
}

// Fonts tried by displayMessageReserveTop(), largest-first, along with their line
// spacing. Shared with displayWebConfig()'s large-display path so both agree on exactly
// how many characters of the largest font fit on one line.
QwiicFont *const displayAutoSizeFonts[] = { &QW_FONT_5X7, &QW_FONT_8X16 };
const uint8_t displayAutoSizeFontLineSpacing[] = { 8, 16 };
const int displayAutoSizeFontCount = 2;
QwiicEpFont *const displayAutoSizeEpFonts[] = { &QW_EP_FONT_5X7, &QW_EP_FONT_8X16, &QW_EP_FONT_10X20 };
const uint8_t displayAutoSizeEpFontLineSpacing[] = { 8, 16, 20 };
const int displayAutoSizeEpFontCount = 3;

// Returns the largest single-size font (biggest line spacing) available for the current
// display_type, matching displayMessageReserveTop()'s largest tier (index [1] of the OLED
// table / [2] of the e-paper table), along with the pixel width displayMessageReserveTop()
// uses for that tier's fit check - note it (intentionally, to match existing behavior)
// checks the e-paper font's width even on OLED displays, since the two both describe an
// "8x16" font and are expected to have the same width.
uint8_t displayLargestFontWidth()
{
    return (present.display_type == DISPLAY_184x88) ? displayAutoSizeEpFonts[2]->width
                                                      : displayAutoSizeEpFonts[1]->width;
}

// Number of characters of displayLargestFontWidth() that fit on one line of the current
// display, using the exact same math as displayMessageReserveTop()'s font-fit check, so
// text pre-trimmed to this length is guaranteed to keep the largest font selected.
int displayCharsForLargestFont(uint8_t kerning)
{
    int maxChars = theDisplay->getWidth() / (displayLargestFontWidth() + kerning);
    if (maxChars < 1)
        maxChars = 1;
    return maxChars;
}

// Advances (by one call, i.e. one display refresh) the starting character of a sliding
// "visible window" over text that's too long to fit in maxChars at once, producing a
// slide-to-the-end / pause / slide-back-to-the-start / pause motion instead of a hard cut
// between two fixed halves. Call this once per display refresh, per piece of text (each
// with its own startChar/direction/pauseUntil state) - the pacing naturally follows
// however often that display is actually redrawn (2 Hz for OLED, every 2s for e-paper),
// so no separate animation timer is needed.
// Returns the number of leading characters currently scrolled past (0 if textLen already
// fits within maxChars).
int displayScrollStep(size_t textLen, int maxChars, int &startChar, int8_t &direction,
                      unsigned long &pauseUntil)
{
    int maxStart = (int)textLen - maxChars;
    if (maxStart <= 0)
    {
        startChar = 0;
        return 0;
    }

    const unsigned long pauseMs = 900; // Dwell time at each end before sliding back

    unsigned long now = millis();
    if (now < pauseUntil)
        return startChar; // Still dwelling at an end - hold position

    startChar += direction;

    if (startChar >= maxStart)
    {
        startChar = maxStart;
        direction = -1;
        pauseUntil = now + pauseMs;
    }
    else if (startChar <= 0)
    {
        startChar = 0;
        direction = 1;
        pauseUntil = now + pauseMs;
    }

    return startChar;
}

// Given a message, display centered
// Updated to do all the things:
//   The font size is automatically maximised according to the display_type
//   If the text contains spaces (only), split words onto separate lines
//   If the text contains \n, \n moves to the next line. Spaces within a line are retained
void displayMessage(const char *message, uint16_t displayTime)
{
    displayMessageReserveTop(message, displayTime, 0);
}

// Same as displayMessage(), but reserves vertical space (in pixels) at the top of the
// display, below which the (auto-sized, vertically-centered) text block is confined - so
// callers that also draw a fixed-position icon (e.g. the WiFi symbol drawn at yPos 0) can
// keep the text from growing large enough to collide with it.
void displayMessageReserveTop(const char *message, uint16_t displayTime, uint8_t topReserve)
{
    if (online.display == true)
    {
        const uint8_t kerning = 1;

        // First, figure out which display we have
        uint8_t xPixels = theDisplay->getWidth();
        uint8_t yPixels = theDisplay->getHeight();

        // Shrink the area considered for font-fit/centering by the reserved top margin
        if (topReserve > yPixels)
            topReserve = 0; // Sanity check - ignore an unreasonable reserve
        uint8_t drawableYPixels = yPixels - topReserve;

        // strtok_r needs char[] and will blow away our separators
        size_t messageLength = strlen(message);
        char messageCopy[messageLength + 1];
        strcpy(messageCopy, message);

        // Next, check if the text contains '\n'
        uint8_t numLF = 0;
        char *preservedPointer;
        char *token = strtok_r(messageCopy, "\n", &preservedPointer);
        while (token != nullptr)
        {
            numLF++;
            token = strtok_r(nullptr, "\n", &preservedPointer);
        }

        //systemPrintf("displayMessage numLF %d: %s\r\n", numLF, message);

        uint8_t numLines = 1; // numLines is at least one
        if (numLF > 1)
        {
            numLines += numLF - 1; // numLF is one more than the number of line feeds
        }
        else
        {
            // Text does not contain \n, so count lines based on spaces
            token = strtok_r(messageCopy, " ", &preservedPointer);
            while (token != nullptr)
            {
                numLines++;
                token = strtok_r(nullptr, " ", &preservedPointer);
            }

            numLines--;
        }

        if (numLines == 0) // Sanity check
        {
            systemPrintf("displayMessage numLines is zero: %s\r\n", message);
            return;
        }

        //systemPrintf("displayMessage numLines %d: %s\r\n", numLines, message);

        // Calculate the longest line length
        // strtok_r blew away our separators, replacing them with null
        size_t longestLine = 0;
        token = messageCopy;
        for (size_t i = 0; i < numLines; i++)
        {
            if (strlen(token) > longestLine)
                longestLine = strlen(token);
            token += strlen(token) + 1; // Skip the null
        }

        if (longestLine == 0) // Sanity check
        {
            systemPrintf("displayMessage longestLine is zero: %s\r\n", message);
            return;
        }

        //systemPrintf("displayMessage longestLine %d: %s\r\n", longestLine, message);

        // Using longestLine and numLines, calculate what font size we can use
        const int numQwiicFonts = displayAutoSizeFontCount;
        QwiicFont *const *qwiicFonts = displayAutoSizeFonts;
        const uint8_t *qwiicFontLineSpacing = displayAutoSizeFontLineSpacing;
        QwiicFont *chosenQwiicFont = nullptr;
        const int numQwiicEpFonts = displayAutoSizeEpFontCount;
        QwiicEpFont *const *qwiicEpFonts = displayAutoSizeEpFonts;
        const uint8_t *qwiicEpFontLineSpacing = displayAutoSizeEpFontLineSpacing;
        QwiicEpFont *chosenQwiicEpFont = nullptr;
        uint8_t chosenLineSpacing = 0;

        if (present.display_type == DISPLAY_184x88)
        {
            // Step through e-paper fonts in reverse height order
            for (int i = numQwiicEpFonts; i > 0; i--)
            {
                // Check if numLines will fit in the drawable area given the line spacing
                if (int(drawableYPixels) >= (int(numLines) * int(qwiicEpFontLineSpacing[i - 1])))
                {
                    // Check if longestLine will fit in xPixels given the font width
                    // Include the kerning
                    if (int(xPixels) >= (int(longestLine) * (int(qwiicEpFonts[i - 1]->width) + int(kerning))))
                    {
                        chosenQwiicEpFont = qwiicEpFonts[i - 1];
                        chosenLineSpacing = qwiicEpFontLineSpacing[i - 1];
                        chosenQwiicFont = qwiicFonts[0]; // Something. Can't leave this nullptr
                        break;
                    }
                }
            }
        }
        else
        {
            // Step through OLED fonts in reverse height order
            for (int i = numQwiicFonts; i > 0; i--)
            {
                // Check if numLines will fit in the drawable area given the line spacing
                if ((int)drawableYPixels >= ((int)numLines * (int)qwiicFontLineSpacing[i - 1]))
                    // Check if longestLine will fit in xPixels given the font width
                    // Include the kerning
                    if ((size_t)xPixels >= (longestLine * (qwiicEpFonts[i - 1]->width + kerning)))
                    {
                        chosenQwiicFont = qwiicFonts[i - 1];
                        chosenLineSpacing = qwiicFontLineSpacing[i - 1];
                        chosenQwiicEpFont = qwiicEpFonts[0]; // Something. Can't leave this nullptr
                        break;
                    }
            }
        }

        if ((chosenQwiicFont == nullptr) || (chosenQwiicEpFont == nullptr))
        {
            systemPrintf("displayMessage no suitable font found: %s\r\n", message);
            return; // Sanity check
        }

        if (chosenLineSpacing == 0) // Sanity check
        {
            systemPrintf("displayMessage chosenLineSpacing is zero: %s\r\n", message);
            return;
        }

        // yPos is the drawable area's mid point (below topReserve) minus half the line spacing
        uint8_t yPos = topReserve + (drawableYPixels / 2) - (chosenLineSpacing / 2);
        // Bump yPos up by half the line spacing for each extra line
        for (uint8_t l = 1; l < numLines; l++)
            yPos -= (chosenLineSpacing / 2);

        theDisplay->erase(); // erase only clears the library graphics buffer

        // drawFrame();

        token = messageCopy;
        for (uint8_t l = 0; l < numLines; l++)
        {
            printTextCenter(token, yPos, *chosenQwiicFont, *chosenQwiicEpFont, kerning, false); // text, y, font type, kerning, inverted
            token += strlen(token) + 1; // Next line, skip the null
            yPos += chosenLineSpacing;
        }

        theDisplay->displayMessage();

        delay(displayTime);
    }
}

void paintResets()
{
    if (settings.enableResetDisplay == true)
    {
        if (present.display_type == DISPLAY_64x48)
        {
            theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7);            // Small font
            theDisplay->setCursor(16 + (8 * 3) + 7, 38); // x, y

            if (settings.enablePrintBufferOverrun == false)
                theDisplay->print(settings.resetCount);
            else
                theDisplay->print(settings.resetCount + bufferOverruns);
        }
        else // if (present.display_type == DISPLAY_128x64)
        {
            theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7);                 // Small font
            theDisplay->setCursor(0, theDisplay->getHeight() - 10); // x, y

            const int bufSize = 20;
            char buf[bufSize] = {0};

            if (settings.enablePrintBufferOverrun == false)
                snprintf(buf, bufSize, "R: %d", settings.resetCount);
            else
                snprintf(buf, bufSize, "R: %d  O: %d", settings.resetCount, bufferOverruns);

            theDisplay->print(buf);
        }
    }
}

// Wrapper
void displayBitmap(uint8_t x, uint8_t y, uint8_t imageWidth, uint8_t imageHeight, const uint8_t *imageData)
{
    theDisplay->bitmap(x, y, (uint8_t *)imageData, imageWidth, imageHeight);
}

// Draws a 1x icons.h bitmap doubled to 2x (each source pixel becomes a 2x2 block). Used on the
// 184x88 e-paper only, until dedicated 2x bitmap art exists - icons.h stays 1x for now
// (epaper_update.md Section 11.4/11.10).
//
// This pixel-doubles into a scratch buffer and draws it through the normal displayBitmap() path,
// rather than plotting individual pixels: COLOR_BLACK/COLOR_WHITE (OLED library) and
// COLOR_ON/COLOR_OFF (e-paper library) are opposite polarities for the same numeric value (e-paper:
// 1 = on/black, OLED: 1 = white), and HYBRID_DISPLAY::pixel() forwards the raw color byte to
// whichever backend without translating between them. Reusing bitmap() - already correct for both
// backends everywhere else in this file - sidesteps that trap entirely.
void displayBitmap2x(uint8_t x0, uint8_t y0, const uint8_t *bitmap, uint8_t width, uint8_t height)
{
    uint8_t width2x = width * 2;
    uint8_t height2x = height * 2;
    uint8_t rows2x = (height2x + 7) / 8;

    // Largest 184x88 icon today is 19x15 (Battery) -> doubled, 38 columns x 4 row-bytes = 152 bytes.
    // 256 leaves headroom without a large stack/static allocation.
    static uint8_t scratch[256];
    if (((uint16_t)width2x * rows2x) > sizeof(scratch))
        return; // Icon too large for the scratch buffer - shouldn't happen for any 184x88 icon
    memset(scratch, 0, (size_t)width2x * rows2x);

    for (uint8_t col = 0; col < width; col++)
    {
        for (uint8_t row = 0; row < height; row++)
        {
            uint8_t srcByte = bitmap[col + (row / 8) * width];
            if ((srcByte & (1 << (row % 8))) == 0)
                continue; // Source pixel is off - scratch already zeroed

            for (uint8_t dx = 0; dx < 2; dx++)
            {
                uint8_t dstCol = col * 2 + dx;
                for (uint8_t dy = 0; dy < 2; dy++)
                {
                    uint8_t dstRow = row * 2 + dy;
                    scratch[dstCol + (dstRow / 8) * width2x] |= (1 << (dstRow % 8));
                }
            }
        }
    }

    displayBitmap(x0, y0, width2x, height2x, scratch);
}

// Queues an icon to draw at 2x instead of native size (184x88 e-paper only - see
// displayBitmap2x()). Mirrors push_back(prop) on the normal iconList, but the 2x queue is drawn
// through a separate loop in displayUpdate() so its bitmaps get pixel-doubled at draw time.
void pushIcon2x(iconPropertyBlinking prop)
{
    iconPropertyList2x.push_back(prop);
}

void displayKeysUpdated()
{
    displayMessage("Keys Updated", 2000);
}

void paintKeyDaysRemaining(int daysRemaining, uint16_t displayTime)
{
    // 28 days
    // until PP
    // keys expire

    if (online.display == true)
    {
        theDisplay->erase();

        if (daysRemaining < 0)
            daysRemaining = 0;

        int rightSideStart = 24; // Force the small text to rightside of screen

        theDisplay->setFont(QW_FONT_LARGENUM, QW_EP_FONT_LARGENUM);

        String days = String(daysRemaining);
        int dayTextWidth = theDisplay->getStringWidth(days);

        int largeTextX = (rightSideStart / 2) - (dayTextWidth / 2); // Center point for x coord

        theDisplay->setCursor(largeTextX, 0);
        theDisplay->print(daysRemaining);

        theDisplay->setFont(QW_FONT_5X7, QW_EP_FONT_5X7);

        int x = ((theDisplay->getWidth() - rightSideStart) / 2) + rightSideStart; // Center point for x coord
        int y = 0;
        int fontHeight = 10;
        int textX;

        textX = x - (theDisplay->getStringWidth("days") / 2); // Starting point of text
        theDisplay->setCursor(textX, y);
        theDisplay->print("Days");

        y += fontHeight;
        textX = x - (theDisplay->getStringWidth("Until") / 2);
        theDisplay->setCursor(textX, y);
        theDisplay->print("Until");

        y += fontHeight;
        textX = x - (theDisplay->getStringWidth("PP") / 2);
        theDisplay->setCursor(textX, y);
        theDisplay->print("PP");

        y += fontHeight;
        textX = x - (theDisplay->getStringWidth("Keys") / 2);
        theDisplay->setCursor(textX, y);
        theDisplay->print("Keys");

        y += fontHeight;
        textX = x - (theDisplay->getStringWidth("Expire") / 2);
        theDisplay->setCursor(textX, y);
        theDisplay->print("Expire");

        theDisplay->displayMessage();

        delay(displayTime);
    }
}

void paintKeyUpdateFail(uint16_t displayTime)
{
    displayMessage("PP\nUpdate\nFailed\nNo Network", displayTime);
}

void paintNtripWiFiFail(uint16_t displayTime, bool Client)
{
    // NTRIP
    // Client or Server
    // Failed
    // No WiFi

    if (Client)
        displayMessage("NTRIP\nClient\nFailed\nNo WiFi", displayTime);
    else
        displayMessage("NTRIP\nServer\nFailed\nNo WiFi", displayTime);
}

void paintKeysExpired()
{
    displayMessage("Keys Expired", 4000);
}

void paintGettingKeys()
{
    displayMessage("Getting Keys", 2000);
}

void paintGettingCredentials()
{
    displayMessage("Getting Creds", 2000);
}

void paintEthernetConnected()
{
    displayMessage("Ethernet Connected", 1000);
}

// If an L-Band is indoors without reception, we have a ~2s wait for the RTC to come online
// Display something while we wait
void paintRTCWait()
{
    displayMessage("RTC Wait", 0);
}

void paintKeyProvisionFail(uint16_t displayTime)
{
    // Whitelist Error

    // ZTP
    // Failed
    // ID:
    // 10chars

    const uint8_t *rtkMacAddress = networkGetMacAddress();
    char temp[50];
    snprintf(temp, sizeof(temp), "Failed\nZTP ID:\n%02X%02X%02X\n%02X%02X%02X\n%02X",
             rtkMacAddress[0], rtkMacAddress[1], rtkMacAddress[2],
             rtkMacAddress[3], rtkMacAddress[4], rtkMacAddress[5],
             productVariant);

    displayMessage(temp, displayTime); // Push internal buffer to display
}

// Show screen while ESP-NOW is pairing
void paintEspNowPairing()
{
    displayMessage("ESP-NOW Pairing", 2000);
}
void paintEspNowPaired()
{
    displayMessage("ESP-NOW Paired", 2000);
}
void paintEspNowPairingTimeout()
{
    displayMessage("ESP-NOW Timeout", 2000);
}

void paintMosaicBooting()
{
    displayMessage("GNSS Booting", 0);
}

void displayNtpStart(uint16_t displayTime)
{
    displayMessage("NTP\n ", displayTime); // Two lines, empty 2nd line
}

void displayNtpStarted(uint16_t displayTime)
{
    displayMessage("NTP Started", displayTime);
}

void displayNtpNotReady(uint16_t displayTime)
{
    displayMessage("Ethernet\nNot Ready", displayTime);
}

void displayNTPFail(uint16_t displayTime)
{
    displayMessage("NTP Failed", displayTime);
}

// When user enters Web Config mode, show splash while web server starts
void displayWebConfigNotStarted()
{
    displayMessage("Web Config", 0);
}

int displayEthernetIcon()
{
    static bool blink;
    uint8_t xPos = (theDisplay->getWidth() - Ethernet_Icon_Width) / 2;
    int yPos = Ethernet_Icon_Height / 2; // yPos is 6

    blink ^= 1;
    if (ethernetLinkUp() || blink)
        displayBitmap(xPos, yPos, Ethernet_Icon_Width, Ethernet_Icon_Height, Ethernet_Icon);

    yPos += Ethernet_Icon_Height * 1.5; // yPos is now 24
    return yPos;
}

void displayWebConfig(std::vector<iconPropertyBlinking> &iconPropertyList)
{
    // Small (64x48) displays keep the small, fixed-position layout that leaves room for
    // the WiFi icon at top-center. Larger displays (128x64 / 184x88) get displayMessage's
    // largest available font instead, with the icon tucked into the upper-left corner
    // (see setWiFiIcon()) so it no longer needs to share space with the text.
    const bool isLargeDisplay = (present.display_type != DISPLAY_64x48);
    // The smooth sliding-window scroll (see displayScrollStep()) is only used on the
    // 128x64 OLED. The 64x48 OLED and the 184x88 e-paper keep the older toggle between
    // showing the first and last portion of overflowing text every 2 seconds - e-paper in
    // particular shouldn't be pushed to redraw any more often than its normal refresh
    // (already throttled elsewhere to preserve panel life), and character-at-a-time
    // scrolling there would just look like an arbitrary single-character jump anyway.
    const bool smoothScroll = (present.display_type == DISPLAY_128x64);
    const uint8_t kerning = 1;
    bool displaySsid = true;
    int fontHeight = 8;
    char myIP[20] = {'\0'};
    char mySSID[SSID_LENGTH + 1] = {'\0'};
    // Independent sliding-window scroll state for the SSID and IP lines (128x64 only, see displayScrollStep())
    static int ssidScrollChar = 0;
    static int8_t ssidScrollDir = 1;
    static unsigned long ssidScrollPauseUntil = 0;
    static int ipScrollChar = 0;
    static int8_t ipScrollDir = 1;
    static unsigned long ipScrollPauseUntil = 0;
    // Toggle-based first-half/last-half state for 64x48 and e-paper
    static bool ssidDisplayFirstHalf;
    static unsigned long ssidDisplayTimer;
    int yPos = WiFi_Symbol_Height + 2;
    bool wifiIconShown = false; // Set true wherever setWiFiIcon() is called below

    // Max characters that fit on one line without getting cut off
    int displayMaxCharacters = isLargeDisplay ? displayCharsForLargestFont(kerning) : 10;
    if (displayMaxCharacters > (int)sizeof(myIP) - 1) // Clamp to myIP's buffer size
        displayMaxCharacters = sizeof(myIP) - 1;

    // Get the SSID and IP Address
#ifndef COMPILE_WIFI
#ifndef COMPILE_ETHERNET
    strcpy(mySSID, "!Compiled");
    strcpy(myIP, "0.0.0.0");
#endif // COMPILE_ETHERNET
#else  // COMPILE_WIFI
    if (wifi.softApOnline())
    {
        setWiFiIcon(&iconPropertyList); // Blink WiFi in center
        wifiIconShown = true;
        snprintf(mySSID, sizeof(mySSID), "%s", wifiSoftApGetSsid());
        strcpy(myIP, wifi.softApIpAddress().toString().c_str());
    }
    else if (networkInterfaceHasInternet(NETWORK_WIFI_STATION))
    {
        setWiFiIcon(&iconPropertyList); // Blink WiFi in center
        wifiIconShown = true;
        snprintf(mySSID, sizeof(mySSID), "%s", wifi.stationSsid());
        strcpy(myIP, wifi.stationIpAddress().toString().c_str());
    }
    else
#ifndef COMPILE_ETHERNET
    {
        strcpy(mySSID, "Error");
        strcpy(myIP, "0.0.0.0");
    }
#endif // COMPILE_ETHERNET
#endif // COMPILE_WIFI

#ifdef COMPILE_ETHERNET
    if (networkInterfaceHasInternet(NETWORK_ETHERNET))
    {
        yPos = displayEthernetIcon();
        displaySsid = false;
        strcpy(myIP, ETH.localIP().toString().c_str());
    }
    else
    {
#ifdef COMPILE_WIFI
        setWiFiIcon(&iconPropertyList); // Blink WiFi in center
        wifiIconShown = true;
        displaySsid = false;
#else  // COMPILE_WIFI
        yPos = displayEthernetIcon();
#endif // COMPILE_WIFI
        strcpy(mySSID, "Error");
        strcpy(myIP, "0.0.0.0");
    }
#endif // COMPILE_ETHERNET

    // Trim SSID/IP to a max length
    mySSID[SSID_LENGTH] = 0;

    if (smoothScroll)
    {
        // 128x64 OLED: slide the visible window across text that's too long to show at once
        int ssidStart = displayScrollStep(strlen(mySSID), displayMaxCharacters, ssidScrollChar,
                                          ssidScrollDir, ssidScrollPauseUntil);
        if (ssidStart > 0)
            memmove(mySSID, &mySSID[ssidStart], strlen(mySSID) - ssidStart + 1); // +1 for the null terminator

        int ipStart = displayScrollStep(strlen(myIP), displayMaxCharacters, ipScrollChar,
                                        ipScrollDir, ipScrollPauseUntil);
        if (ipStart > 0)
            memmove(myIP, &myIP[ipStart], strlen(myIP) - ipStart + 1);
    }
    else
    {
        // 64x48 and e-paper: toggle between showing the first and last portion every 2s.
        // E-paper already redraws only every 2s (see displayUpdate()), so flip on every
        // redraw. Comparing against a 2s timer there races the redraw interval (reset()
        // can block on a busy panel), causing the toggle to skip frames.
        if ((present.display_type == DISPLAY_184x88) || ((millis() - ssidDisplayTimer) > 2000))
        {
            ssidDisplayTimer = millis();
            ssidDisplayFirstHalf = !ssidDisplayFirstHalf;
        }

        if ((strlen(mySSID) > (size_t)displayMaxCharacters) && !ssidDisplayFirstHalf)
            memmove(mySSID, &mySSID[strlen(mySSID) - displayMaxCharacters], displayMaxCharacters);

        if ((strlen(myIP) > (size_t)displayMaxCharacters) && !ssidDisplayFirstHalf)
            memmove(myIP, &myIP[strlen(myIP) - displayMaxCharacters], displayMaxCharacters);
    }

    mySSID[displayMaxCharacters] = '\0';
    myIP[displayMaxCharacters] = '\0';

    char temp[50];
    snprintf(temp, sizeof(temp), "%s%s\nIP:\n%s",
             displaySsid ? "SSID:\n" : "",
             mySSID,
             myIP);

    // On small displays the WiFi icon sits top-center, in the text block's way, so reserve
    // room for it. On large displays the icon is in the upper-left corner (see
    // setWiFiIcon()), clear of the centered text, so no reserve is needed.
    uint8_t topReserve = (wifiIconShown && !isLargeDisplay) ? (WiFi_Symbol_Height + 2) : 0;
    displayMessageReserveTop(temp, 100, topReserve);
}

// Show GNSS update - button exit
void paintGnssUpdate()
{
    paintGenericUpdate("GNSS", "Update");
}
void paintImuUpdate()
{
    paintGenericUpdate("IMU", "Update");
}
void paintLoRaUpdate()
{
    paintGenericUpdate("LoRa", "Update");
}
void paintLoRaDirectRx()
{
    paintGenericUpdate("LoRa", "RX Direct");
}
void paintLoRaDirectTx()
{
    paintGenericUpdate("LoRa", "TX Test");
}
void paintGenericUpdate(const char *device, const char *update)
{
    char temp[50];
    snprintf(temp, sizeof(temp), "%s\n%s\nButton\nTo Exit", device, update);
    displayMessage(temp, 100);
}

