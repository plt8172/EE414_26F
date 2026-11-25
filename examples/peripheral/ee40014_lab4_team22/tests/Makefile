CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter
CPPFLAGS += -Istubs

.PHONY: test clean

test: test_main test_audio
	./test_main
	./test_audio

test_main: test_main.c $(wildcard stubs/*.h) ../main.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -ffunction-sections -fdata-sections $< -Wl,-dead_strip -o $@

test_audio: test_audio.c ../audio_stream.c ../audio_stream.h ../kws.h
	$(CC) $(CFLAGS) $< -o $@

clean:
	$(RM) test_main test_audio
