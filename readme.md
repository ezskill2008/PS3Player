PS3Player - An open source hobby playstation 3 emulator.

DISCLAIMER! THIS PROJECT IS NOT COMPLETE OR GUARANTEED TO WORK.
THE AUTHOR IS NOT RESPONSIBLE FOR ANY ISSUES RELATING TO USE.
CONTENTS MAY BE REUSED FROM OTHER SOURCES.

Currently working:\
ISO Disk Decoding and Streaming.\
SELF -> ELF Decoding using provided ps3 keys.\
Instruction decoding and some implementations.\
Full dissassembly for ppu elf.\
Full firmware installation (4.93 CEX tested and recommended)

Key file should be as follows:\
type (app, seven, npdrm), selfType (or - in case not used), revision, erk, riv.

Add any permutations your games might need, errors looding encrypted files are most likely to come from here.
System keys are not provided with this project, though they can easily be found on the ps3 dev wiki.

For running the current build (commit 0df3b78) the following values are used:\
SELF 0x03 0x0000 ERK RIV\
SELF 0x04 0x0000 ERK RIV\
SELF 0x04 0x0001 ERK RIV\
SELF 0x04 0x0016 ERK RIV\
SELF 0x04 0x001C ERK RIV\
SELF 0x08 0x0000 ERK RIV\
PKG  0x00 0x0000 ERK RIV\
PKG  0x01 0x0000 ERK RIV

Notes to self:\
sys_** files need to be fully verified to use correct types.
