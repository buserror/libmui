# Makefile
#
# Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
#
# SPDX-License-Identifier: MIT

TARGET 			:= mii_ui_tests
LIBMUI 			:= ../../
MII 			:= ../../../

ASSET_DIRS 		+= $(MII)/resources

all 			: $(TARGET)

include $(LIBMUI)/tests/Makefile.app

# Add MII-specific paths for external source files
vpath %.c $(MII)/ui_gl
CPPFLAGS		+= -I$(MII)/ui_gl -I$(MII)/src -I$(MII)/src/format -I$(MII)/src/roms -I$(MII)/src/drivers
CPPFLAGS		+= -I$(MII)/contrib -I$(MII)/libmish/src

MII_UI_OBJ := $(OBJ)/mii_mui_slots.o \
				$(OBJ)/mii_mui_loadbin.o \
				$(OBJ)/mii_mui_1mb.o \
				$(OBJ)/mii_mui_2dsk.o \
				$(OBJ)/mii_mui_about.o \
				$(OBJ)/mii_mui_ssc.o \
				$(OBJ)/mii_mui_joystick.o \
				$(OBJ)/mii_mui_prefs.o \
				$(OBJ)/mii_mui_utils.o

# Add MII-specific objects to the ELF shared object
$(ELF_SO) : $(MII_UI_OBJ)

# Special compile flag for mii_mui_about
$(OBJ)/mii_mui_about.o : CPPFLAGS+=-DMII_ICON64_DEFINE

clean::
	rm -f $(MII_UI_OBJ)
