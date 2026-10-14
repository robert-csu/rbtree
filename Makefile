CC := gcc-14
CFLAGS := -std=c23 -Wall -Wextra -Werror -g -O1 -Iinclude -Itests -Isrc -pthread -D_POSIX_C_SOURCE=200809L
SRC := src/rbtree.c tests/fault_alloc.c src/pool.c
TSRC := tests/test_rbtree.c
BIN := build/test_rbtree
FUZZBIN := build/fuzz
HDRS := include/rbtree.h src/pool.h tests/fault_alloc.h tests/insert_tests.h tests/delete_tests.h tests/fault_tests.h tests/pool_tests.h tests/aux_test.h
all: $(BIN) $(FUZZBIN)
$(BIN): $(SRC) $(TSRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) $(TSRC) -o $@ -Wl,--wrap=malloc
$(FUZZBIN): $(SRC) tests/fuzz.c $(HDRS)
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
DISTNAME := rbtree-lab
DISTFILES := Makefile CLAUDE.md REFLECTION.md PROMPTLOG.md src include tests claude .git
TARBALL := $(DISTNAME).tar.gz
zip: $(TARBALL)
$(TARBALL): $(DISTFILES)
	rm -rf $(DISTNAME) $@
	mkdir $(DISTNAME)
	cp -r $(DISTFILES) $(DISTNAME)/
	tar -czf $@ $(DISTNAME)
	rm -rf $(DISTNAME)
clean:
	rm -rf build $(TARBALL)
.PHONY: all test asan memcheck clean zip $(TARBALL)
