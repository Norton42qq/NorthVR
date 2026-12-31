# Copyright (c) 2027 Nortonqq (https://github.com/norton42qq)
# NorthVR source code is published under the MIT License. See LICENSE.
# SPDX-License-Identifier: MIT

QT := Qt6Widgets Qt6Network Qt6Concurrent
QT_FLAGS := $(shell pkg-config --cflags $(QT))
QT_LIBS := $(shell pkg-config --libs $(QT))
RCC ?= $(shell pkg-config --variable=libexecdir Qt6Core)/rcc
LRELEASE ?= $(shell pkg-config --variable=bindir Qt6Core)/lrelease
KF6 ?= /usr/include/KF6
FLAGS := -std=c++20 -fPIC -I. $(QT_FLAGS) -I$(KF6)/KColorScheme -I$(KF6)/KConfig -I$(KF6)/KConfigCore
ASSETS := legacy.json northvr.svg dymka.png
BREEZE := $(wildcard third_party/breeze/icons/*.svg third_party/breeze/*.txt)
OBJECTS := build/main.o build/resources.o

.DELETE_ON_ERROR:
.PHONY: all clean

all: build/northvr

build:
	mkdir -p $@

build/northvr: build/main.o build/resources.o
	$(CXX) $(LDFLAGS) $^ -lKF6ColorScheme -lKF6ConfigCore $(QT_LIBS) $(LDLIBS) -o $@

build/northvr_en.qm: i18n/northvr_en.ts Makefile | build
	$(LRELEASE) $< -qm $@

build/resources.qrc: Makefile $(ASSETS) $(BREEZE) build/northvr_en.qm third_party/breeze/icons third_party/breeze | build
	@{ echo '<RCC><qresource prefix="/">'; \
	for f in $(ASSETS); do echo "<file alias=\"$$f\">../$$f</file>"; done; \
	echo '<file alias="i18n/northvr_en.qm">northvr_en.qm</file>'; \
	echo '</qresource><qresource prefix="/breeze">'; \
	for f in $(BREEZE:third_party/breeze/%=%); do echo "<file alias=\"$$f\">../third_party/breeze/$$f</file>"; done; \
	echo '</qresource></RCC>'; } > $@

build/resources.cpp: build/resources.qrc
	$(RCC) --name northvr $< -o $@

build/main.o: main.cpp
build/resources.o: build/resources.cpp

$(OBJECTS): Makefile | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) -MMD -MP -c $(filter %.cpp,$^) -o $@

clean:
	$(RM) $(OBJECTS) $(OBJECTS:.o=.d) build/northvr \
		build/resources.cpp build/resources.qrc build/northvr_en.qm

-include $(OBJECTS:.o=.d)
