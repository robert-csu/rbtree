CC := gcc-14
CFLAGS := -std=c23 -Wall -Wextra -Werror -g -O1 -Iinclude
SRC := src/rbtree.c
TSRC := tests/test_rbtree.c
BIN := build/test_rbtree
FUZZBIN := build/fuzz
all: $(BIN) $(FUZZBIN)
$(BIN): $(SRC) $(TSRC) tests/insert_tests.h tests/delete_tests.h include/rbtree.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) $(TSRC) -o $@ -Wl,--wrap=malloc
$(FUZZBIN): $(SRC) tests/fuzz.c tests/insert_tests.h tests/delete_tests.h include/rbtree.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) tests/fuzz.c -o $@ -Wl,--wrap=malloc
test: $(BIN) $(FUZZBIN)
	./$(BIN) && ./$(FUZZBIN) 100000
asan: CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
asan: clean test
memcheck: all
	valgrind --leak-check=full --show-leak-kinds=all \
		--error-exitcode=1 ./$(BIN)
	valgrind --leak-check=full --show-leak-kinds=all \
		--error-exitcode=1 ./$(FUZZBIN) 20000
DISTNAME := Robert_ONeil_rbtree
DISTFILES := Makefile NOTES.md CLAUDE.md src include tests $(wildcard *.jsonl)
zip: $(DISTNAME).zip
$(DISTNAME).zip: $(DISTFILES)
	rm -f $@
	zip -r $@ $(DISTFILES)
clean:
	rm -rf build $(DISTNAME).zip
.PHONY: all test asan memcheck clean zip