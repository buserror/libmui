# Makefile.app
# Standard included Makefile for libmui tests/apps
#
# Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
# SPDX-License-Identifier: MIT

ifndef TARGET
$(error TARGET is not defined before including Makefile.app)
endif
ifndef LIBMUI
$(error LIBMUI is not defined before including Makefile.app)
endif

# Include common definitions
include $(LIBMUI)/Makefile.common

# Include asset handling
include $(LIBMUI)/tests/Makefile.assets

ELF_SO		:= $(OBJ)/$(TARGET).elf.so
FINAL_APP	:= $(APP)/$(TARGET).mapp

PLUGIN_SRC	:= $(LIBMUI)/mui_shell/mui_shell_plugin.c
PLUGIN_OBJ	:= $(OBJ)/mui_shell_plugin.o

.PHONY: $(TARGET)
$(TARGET): $(FINAL_APP)

# Compile plugin support
$(PLUGIN_OBJ): $(PLUGIN_SRC) | $(OBJ)
	@echo "  CC      $<"
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

# Build the plain ELF shared library
# Apps can append to $(ELF_SO) dependencies to add objects
$(ELF_SO): $(OBJ)/$(TARGET).o $(PLUGIN_OBJ) $(LIB)/libmui.a | $(O)
	@echo "  LDSO    $@"
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) -shared -fPIC -o $@.temp \
			${filter %.o, $^} ${filter %.a, $^} $(LDLIBS) && \
		mv $@.temp $@

# Generate the final .mapp by concatenating the ELF and the ZIP
$(FINAL_APP): $(ELF_SO) $(ZIP_FILE) | $(APP)
	@echo "  MKAPP   $@"
	$(Q)cat $(ELF_SO) $(ZIP_FILE) > $@.temp
	$(Q)chmod +x $@.temp
	$(Q)mv $@.temp $@

clean::
	rm -rf $(FINAL_APP) $(ELF_SO)

-include $(OBJ)/*.d
