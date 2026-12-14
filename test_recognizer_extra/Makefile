# Host unit tests for the Shazam path (pure C, no ESP-IDF needed).
# Kept separate from test/ on purpose. Run: make -C test_recognizer_extra
CC ?= cc
CJSON_DIR ?= ../managed_components/espressif__cjson/cJSON
CFLAGS += -std=c11 -O1 -g -Wall -Wextra -Werror -D_DEFAULT_SOURCE -I../components/recognizer/include -I$(CJSON_DIR)
SAN ?= -fsanitize=address,undefined -fno-omit-frame-pointer
SRCS = test_main.c ../components/recognizer/pcm_resample.c ../components/recognizer/shazam_parse.c ../components/recognizer/wiim_parse.c

run: recognizer_extra_tests
	./recognizer_extra_tests

recognizer_extra_tests: $(SRCS) cJSON.o
	$(CC) $(CFLAGS) $(SAN) -o $@ $(SRCS) cJSON.o -lm

# Third-party cJSON is compiled without -Werror.
cJSON.o: $(CJSON_DIR)/cJSON.c
	$(CC) -std=c11 -O1 -g -w $(SAN) -I$(CJSON_DIR) -c -o $@ $<

clean:
	rm -rf recognizer_extra_tests recognizer_extra_tests.dSYM cJSON.o

.PHONY: run clean
