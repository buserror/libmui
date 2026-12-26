# Makefile
#
# Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
#
# SPDX-License-Identifier: MIT

TARGET 			:= mui_dialog_editor

LIBMUI 			:= ../../
VPATH			:= src

all 			: $(TARGET)

include $(LIBMUI)tests/Makefile.app

CFLAGS			+= -Isrc

$(ELF_SO) : $(OBJ)/$(TARGET).o \
			$(OBJ)/mui_document.o \
			$(OBJ)/mui_dialog_props.o \
			$(OBJ)/mui_dlge_palette.o \
			$(OBJ)/mui_dlge_undo.o \
			$(OBJ)/mui_dlge_editor.o \
			$(OBJ)/mui_dlge_control_props.o \
			$(OBJ)/mui_cdef_align.o \
			$(OBJ)/mui_dlge_select.o
