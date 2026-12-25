TARGET = lowwater
OBJS = main.o
CFLAGS = -O2 -G0 -Wall
LIBS = -lpspgu -lpspaudiolib -lpspaudio -lm
BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Low Water
PSP_EBOOT_ICON = ICON0.png
PSP_EBOOT_PIC1 = PIC1.png
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
