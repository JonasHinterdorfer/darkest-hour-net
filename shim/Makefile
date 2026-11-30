CC      = i686-w64-mingw32-gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter -Wno-cast-function-type
LDFLAGS = -shared -static-libgcc -Wl,--enable-stdcall-fixup
LIBS    = -lole32 -luuid -ldxguid -lws2_32 -luser32
OUT     = ../build

$(OUT)/dhnet.dll: dhnet.c net.c methods.h dhnet.h dhnet.def
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ dhnet.c net.c dhnet.def $(LIBS)

clean:
	rm -f $(OUT)/dhnet.dll
.PHONY: clean
