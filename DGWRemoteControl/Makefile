SRCS = $(wildcard *.cpp)
OBJS = $(SRCS:.cpp=.o)
DEPS = $(SRCS:.cpp=.d)

dgwremotecontrol: ../VersionInfo/VersionInfo.a $(OBJS) ../DStarBase/DStarBase.a ../BaseCommon/BaseCommon.a
	$(CC) $(CPPFLAGS) -o dgwremotecontrol $(OBJS) ../VersionInfo/VersionInfo.a ../DStarBase/DStarBase.a ../BaseCommon/BaseCommon.a $(LDFLAGS) $(MQTT_LIBS)

%.o : %.cpp
	$(CC) -I../Common -I../BaseCommon  -I../DStarBase -I../VersionInfo -DCFG_DIR='"$(CFG_DIR)"' $(CPPFLAGS) -MMD -MD -c $< -o $@
-include $(DEPS)

.PHONY clean:
clean:
	$(RM) *.o *.d dgwremotecontrol

.PHONY install:
install: dgwremotecontrol
# copy executable
	@cp -f dgwremotecontrol $(BIN_DIR)

# copy and adjust config
	@cp -fn example.cfg $(CFG_DIR)/dgwremotecontrol.cfg

../BaseCommon/BaseCommon.a:
../DStarBase/DStarBase.a:
../VersionInfo/VersionInfo.a:
