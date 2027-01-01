#
#   Copyright (C) 2021-2027 by Geoffrey Merck F4FXL / KC3FRA
#
#   This program is free software; you can redistribute it and/or modify
#   it under the terms of the GNU General Public License as published by
#   the Free Software Foundation; either version 2 of the License, or
#   (at your option) any later version.
#
#   This program is distributed in the hope that it will be useful,
#   but WITHOUT ANY WARRANTY; without even the implied warranty of
#   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#   GNU General Public License for more details.
#
#   You should have received a copy of the GNU General Public License
#   along with this program; if not, write to the Free Software
#   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
#

export BIN_DIR=/usr/local/bin
export CFG_DIR=/usr/local/etc/
export DATA_DIR=/usr/local/share/dstargateway.d/
export LOG_DIR=/var/log/dstargateway/

ifeq ($(ENABLE_DEBUG), 1)
# choose this if you want debugging help
export CPPFLAGS=-g -rdynamic -DBOOST_STACKTRACE_USE_ADDR2LINE -DDEBUG_DSTARGW -no-pie -fno-pie -ggdb -W -Wall -Wshadow -Wformat-security -Werror -std=c++17
export LDFLAGS=-ldl -no-pie -fno-pie
else
# or, you can choose this for a much smaller executable without debugging help
export CPPFLAGS=-W -O3 -Wall -Wshadow -Wformat-security -Werror -std=c++17 -DNDEBUG
endif

export CC=g++
export LDFLAGS+= -lcurl -pthread

ifeq ($(USE_MQTT), 1)
export CPPFLAGS+= -DUSE_MQTT
export MQTT_LIBS=-lmosquitto
endif

ifeq ($(USE_GPSD), 1)
export CPPFLAGS+= -DUSE_GPSD
export GPSD_LIBS=-lgps
endif

ifeq ($(USE_OPENDHT), 1)
export CPPFLAGS+= -DUSE_OPENDHT
export OPENDHT_CFLAGS:=$(shell pkg-config --cflags opendht)
export OPENDHT_LIBS:=$(shell pkg-config --libs opendht)
export DHT_ARCHIVE=DHT/DHT.a
endif

.PHONY: all
all: DStarGateway/dstargateway  DGWRemoteControl/dgwremotecontrol DGWTextTransmit/dgwtexttransmit DGWTimeServer/dgwtimeserver DGWVoiceTransmit/dgwvoicetransmit #tests

APRS/APRS.a: BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C APRS

Common/Common.a: APRS/APRS.a BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C Common

BaseCommon/BaseCommon.a: FORCE
	$(MAKE) -C BaseCommon

DStarBase/DStarBase.a: BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C DStarBase

DStarGateway/dstargateway : $(DHT_ARCHIVE) VersionInfo/VersionInfo.a $(OBJS) APRS/APRS.a Common/Common.a DStarBase/DStarBase.a IRCDDB/IRCDDB.a BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C DStarGateway

DGWRemoteControl/dgwremotecontrol: VersionInfo/VersionInfo.a $(OBJS) DStarBase/DStarBase.a BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C DGWRemoteControl

DGWTextTransmit/dgwtexttransmit: $(OBJS) DStarBase/DStarBase.a BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C DGWTextTransmit

DGWTimeServer/dgwtimeserver: VersionInfo/VersionInfo.a $(OBJS) DStarBase/DStarBase.a BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C DGWTimeServer

DGWVoiceTransmit/dgwvoicetransmit: $(OBJS) DStarBase/DStarBase.a BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C DGWVoiceTransmit

DHT/DHT.a: FORCE
	$(MAKE) -C DHT

IRCDDB/IRCDDB.a: BaseCommon/BaseCommon.a FORCE
	$(MAKE) -C IRCDDB

VersionInfo/VersionInfo.a: FORCE
	$(MAKE) -C VersionInfo

.PHONY: clean
clean:
	$(MAKE) -C Tests clean
	$(MAKE) -C APRS clean
	$(MAKE) -C BaseCommon clean
	$(MAKE) -C Common clean
	$(MAKE) -C DGWRemoteControl clean
	$(MAKE) -C DGWTextTransmit clean
	$(MAKE) -C DGWTimeServer clean
	$(MAKE) -C DGWVoiceTransmit clean
	$(MAKE) -C DHT clean
	$(MAKE) -C DStarBase clean
	$(MAKE) -C DStarGateway clean
	$(MAKE) -C IRCDDB clean
	$(MAKE) -C VersionInfo clean

-include $(DEPS)

# install, uninstall and removehostfiles need root privileges
.PHONY: newhostfiles
newhostfiles :
	@echo "Fetching new host files"
	@mkdir -p $(DATA_DIR)
	@wget http://www.pistar.uk/downloads/DExtra_Hosts.txt -nv -O $(DATA_DIR)/DExtra_Hosts.txt
	@wget http://www.pistar.uk/downloads/DCS_Hosts.txt -nv -O $(DATA_DIR)/DCS_Hosts.txt
	@wget http://www.pistar.uk/downloads/DPlus_Hosts.txt -nv -O $(DATA_DIR)/DPlus_Hosts.txt

.PHONY: install-pistar
install-pistar:
	@sh scripts/install-pistar.sh

.PHONY: install
install : DStarGateway/dstargateway DGWRemoteControl/dgwremotecontrol
# install accessories
	$(MAKE) -C DGWRemoteControl install
	$(MAKE) -C DGWTextTransmit install
	$(MAKE) -C DGWTimeServer install
	$(MAKE) -C DGWVoiceTransmit install
	
# create user for daemon
	@useradd --user-group -M --system dstar --shell /bin/false || true

# Create directories
	@mkdir -p $(CFG_DIR)
	@mkdir -p $(DATA_DIR)
	@mkdir -p $(BIN_DIR)
	@mkdir -p $(LOG_DIR)
	@chown dstar:dstar $(LOG_DIR)
	@chown dstar:dstar $(DATA_DIR)

# Install data
	$(MAKE) -C Data install
	@chown -R dstar:dstar $(DATA_DIR)

# install services executables
	$(MAKE) -C DStarGateway install

.PHONY: uninstall
uninstall :
	systemctl stop dstargateway.service || true
	systemctl disable dstargateway.service || true
	@rm -f /lib/systemd/system/dstargateway.service
	@systemctl daemon-reload
	@rm -f $(BIN_DIR)/dstargateway
#	@rm -f $(CFG_DIR)/dstargateway.cfg
# Only remove folder content
	@rm -f $(DATA_DIR)/* 

.PHONY: removehostfiles
removehostfiles :
	@rm -f $(DATA_DIR)/DExtra_Hosts.txt
	@rm -f $(DATA_DIR)/DCS_Hosts.txt
	@rm -f $(DATA_DIR)/DPlus_Hosts.txt

.PHONY: tests run-tests test-mqtt-schema test-mqtt-events
tests : $(DHT_ARCHIVE) VersionInfo/VersionInfo.a $(OBJS) APRS/APRS.a Common/Common.a DStarBase/DStarBase.a IRCDDB/IRCDDB.a BaseCommon/BaseCommon.a FORCE
	@$(MAKE) -C Tests dstargateway_tests

test-mqtt-schema:
	python3 Tests/MQTT/test_schema.py

ifeq ($(USE_MQTT), 1)
run-tests: test-mqtt-schema test-mqtt-events

test-mqtt-events: tests
	python3 -B Tests/MQTT/test_events.py
else
test-mqtt-events:
	@echo "Use make USE_MQTT=1 test-mqtt-events after cleaning any non-MQTT build." >&2
	@exit 1
endif

run-tests: tests
	@$(MAKE) -C Tests run-tests

FORCE:
	@true
