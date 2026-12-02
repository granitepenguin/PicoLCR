# PicoLCR
Web Enabled Pico LCR meter

Adafruit Libraries being used for Capacitive touch and eventually TFT display:

<img width="281" height="620" alt="578710219-245242b9-7820-4f7b-8994-2059b75028af" src="https://github.com/user-attachments/assets/eb3e4286-bc33-46d4-8d43-bdd95f336685" />

# Things to install:
RP2040 board library: add https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json link under the Board Manager  
TFT_eSPI library: for screen display  
Adafruit FT6206 Library: For capacitive touch display support (accept all library dependencies)


# Updates to make:
The display is using the TFT_eSPI library. To get the correct pinouts, replace the User_setup files found in the TFT_eSPI library directory.  

## License and Attribution

PicoLCR is derived from the
[RaspberryPiPicoWTFTOscilloscope](https://github.com/siliconvalley4066/RaspberryPiPicoWTFTOscilloscope)
project and contains substantial modifications and additional functionality.

The upstream project is distributed under the GNU General Public License
version 3 (GPLv3). PicoLCR is likewise distributed under GPLv3.

The upstream project contains or incorporates code credited to additional
authors and projects. Existing copyright, attribution, and licensing notices
in those source files are preserved.

See [LICENSE](LICENSE) for the complete license terms and [NOTICE](NOTICE)
for additional attribution and modification information.
