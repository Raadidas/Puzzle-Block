# CIA packaging

Title: PuzzleBlock  
Author: Raadidas

Build the ELF with the normal Makefile, then run `sh cia/build-cia.sh` with Project CTR's `makerom` on PATH. Set MAKEROM to its executable path if needed.

The package uses makerom's homebrew test signing target. Installation on a physical system requires compatible custom firmware. The HOME Menu banner has a silent audio track. The title ID is 000400000F4B3100. Check for an existing title with this ID before installing.

The RSF explicitly declares the graphics, input, audio and filesystem services used by the game.
