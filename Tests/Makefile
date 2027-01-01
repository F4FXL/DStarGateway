# Copyright (c) 2021-2027 by Geoffrey Merck F4FXL / KC3FRA

SRCS = $(wildcard *.cpp) $(wildcard */*.cpp)
ifeq ($(USE_OPENDHT), 1)
DHT/%.o: CPPFLAGS += -I../DHT $(OPENDHT_CFLAGS)
else
SRCS := $(filter-out DHT/%,$(SRCS))
endif

REMOTE_OBJS = $(patsubst ../DGWRemoteControl/%.cpp,%.o,$(wildcard ../DGWRemoteControl/RemoteControl*.cpp))
OBJS = $(SRCS:.cpp=.o) DStarGatewayConfig.o RepeaterProtocolHandlerFactory.o MQTTConnection.o LogMQTTTarget.o MQTTEvents.o RemoteMQTTHandler.o $(REMOTE_OBJS)
DEPS = $(OBJS:.o=.d)

dstargateway_tests: $(addprefix ../,$(DHT_ARCHIVE)) ../VersionInfo/VersionInfo.a $(OBJS) ../APRS/APRS.a ../IRCDDB/IRCDDB.a ../DStarBase/DStarBase.a ../BaseCommon/BaseCommon.a  ../Common/Common.a
	$(CC) $(CPPFLAGS) -o dstargateway_tests $(OBJS) ../Common/Common.a ../APRS/APRS.a ../DStarBase/DStarBase.a ../IRCDDB/IRCDDB.a ../VersionInfo/VersionInfo.a ../BaseCommon/BaseCommon.a $(addprefix ../,$(DHT_ARCHIVE)) $(LDFLAGS) $(MQTT_LIBS) $(OPENDHT_LIBS) -lgtest -lgtest_main -lgmock

DStarGatewayConfig.o RepeaterProtocolHandlerFactory.o MQTTConnection.o LogMQTTTarget.o MQTTEvents.o RemoteMQTTHandler.o: %.o: ../DStarGateway/%.cpp
	$(CC) $(CPPFLAGS) -DUNIT_TESTS -I../Common -I../BaseCommon -I../DStarBase -I../IRCDDB -I../VersionInfo -MMD -c $< -o $@

$(REMOTE_OBJS): %.o: ../DGWRemoteControl/%.cpp
	$(CC) $(CPPFLAGS) -DUNIT_TESTS -I../Common -I../BaseCommon -I../DStarBase -I../VersionInfo -MMD -c $< -o $@

%.o : %.cpp
	$(CC) $(CPPFLAGS) -DUNIT_TESTS -I../APRS -I../Common -I../BaseCommon -I../DStarBase -I../IRCDDB -I../VersionInfo -MMD -MD -c $< -o $@

-include $(DEPS)

.PHONY: run-tests
run-tests: dstargateway_tests
	./dstargateway_tests

.PHONY clean :
clean :
	find . -name "*.o" -type f -delete
	find . -name "*.d" -type f -delete
	$(RM) *.o *.d dstargateway_tests

../APRS/APRS.a:
../Common/Common.a:
../DStarBase/DStarBase.a:
../BaseCommon/BaseCommon.a:
../IRCDDB/IRCDDB.a:
../VersionInfo/VersionInfo.a:
