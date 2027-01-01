SRCS = $(wildcard *.cpp)
OBJS = $(SRCS:.cpp=.o)
DEPS = $(SRCS:.cpp=.d)

DHT.a: $(OBJS)
	$(AR) rcs DHT.a $(OBJS)

%.o : %.cpp
	$(CC) $(OPENDHT_CFLAGS) $(CPPFLAGS) -MMD -MD -c $< -o $@
-include $(DEPS)

clean:
	$(RM) *.o *.d DHT.a
