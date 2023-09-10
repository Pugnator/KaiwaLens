.DEFAULT_GOAL := all
MAKE:=make
WINRES:=windres
RM:=rm -rf
STRIP:=strip
GPP:=g++
GCC:=gcc
AR:=ar
LD:=GPP
COPY:=cp
MKDIR_P:=mkdir -p
OBJDIR:=build
SRCDIR:=cpp
LUA:=../wakacmd.exe
LUATESTDIR:=lua

CPP_VER := --std=gnu++2b
OPTIM := -g -O0

GTEST:=googletest/googletest
TESTSRCDIR:=$(GTEST)/src

FMT:=../externals/fmt
SQLPP:=../externals/SQLiteCpp
LIBXML2:=../externals/libxml2
SQLPP:=../externals/SQLiteCpp

TEST_UNICODE_EXEC:=test_unicode.exe
TEST_DB_EXEC:=test_db.exe
TEST_KANA_EXEC:=test_kana.exe
TEST_GRAMMAR_EXEC:=test_grammar.exe
TEST_SEARCH_EXEC:=test_search.exe
TEST_NOTES_EXEC:=test_notes.exe

TESTCASE_GRAMMAR:=\
	$(SRCDIR)/grammar/verb/tst_verb_group.cc	

TESTCASE_UNICODE:=\
	$(SRCDIR)/unicode/tst_conversion.cc	

TESTCASE_KANA:=\
	$(SRCDIR)/kana/tst_translit.cc	\
	$(SRCDIR)/kana/tst_kana_proc.cc \
	$(SRCDIR)/kana/tst_kana_endings.cc	

TESTCASE_SEARCH:=\
	$(SRCDIR)/test_dictsearch/tst_basic_search.cc	

TESTCASE_DB:=\
	$(SRCDIR)/update/tst_dicts.cc \
	$(SRCDIR)/update/tst_memory_usage.cc \
	$(SRCDIR)/update/tst_corpus.cc
	
TESTCASE_NOTES:=\
	$(SRCDIR)/notes/tst_usernotes.cc
	

TESTS := $(TEST_KANA_EXEC) $(TEST_DB_EXEC) $(TEST_UNICODE_EXEC) $(TEST_GRAMMAR_EXEC) $(TEST_SEARCH_EXEC) $(TEST_NOTES_EXEC)

TESTCASE_DB_OBJ:=$(TESTCASE_DB:%.cc=$(OBJDIR)/%.o)
TESTCASE_KANA_OBJ:=$(TESTCASE_KANA:%.cc=$(OBJDIR)/%.o)
TESTCASE_UNICODE_OBJ:=$(TESTCASE_UNICODE:%.cc=$(OBJDIR)/%.o)
TESTCASE_GRAMMAR_OBJ:=$(TESTCASE_GRAMMAR:%.cc=$(OBJDIR)/%.o)
TESTCASE_SEARCH_OBJ:=$(TESTCASE_SEARCH:%.cc=$(OBJDIR)/%.o)
TESTCASE_NOTES_OBJ:=$(TESTCASE_NOTES:%.cc=$(OBJDIR)/%.o)

CXXFLAGS:= $(CPP_VER) $(OPTIM) -DCSV_IO_NO_THREAD -DGTEST_OS_WINDOWS_MINGW -Wno-deprecated-declarations -fprofile-arcs -ftest-coverage
CXXFLAGS+= -Wno-register -pthread -fmodules-ts -I../externals/miniz -I../src -I$(FMT)/include
CXXFLAGS+= -I$(GTEST)/include -I$(GTEST) -I../include -I../include/nihongo/ -I../include/dicts -I$(SQLPP)/include

LDFLAGS:= -Wl,--gc-sections -lstdc++fs  -L../externals/zlib/build -lgcov --coverage
LDFLAGS+= -L../ -lwaka -L../externals/curl/build/lib -lcurl  -L../externals/lua/src -llua
LDFLAGS+= -L$(FMT)/build -lfmt -L$(LIBXML2)/build -lxml2 -L$(SQLPP)/build -lsqlitecpp -L$(SQLPP)/build/sqlite3 -lsqlite3 -lzlibstatic

DEPS:=$(OBJCPP:.o=.d)
DEPS+=$(OBJC:.o=.d)

DEPS+=$($(OBJDIR)/app.o=.d)

$(OBJDIR)/gtest.o: $(TESTSRCDIR)/gtest-all.cc	
	$(MKDIR_P) `dirname $@`
	$(GPP) -c $(CXXFLAGS) -o $@ $<

$(OBJDIR)/gtest_main.o: $(TESTSRCDIR)/gtest_main.cc
	$(MKDIR_P) `dirname $@`
	$(GPP) -c $(CXXFLAGS) -o $@ $< 

$(OBJDIR)/%.o: %.cc
	$(MKDIR_P) `dirname $@`
	$(GPP) -c $(CXXFLAGS) -MMD -o $@ $< 

.PHONY: $(TEST_KANA_EXEC)
$(TEST_KANA_EXEC): $(TESTCASE_KANA_OBJ) $(OBJDIR)/gtest.o $(OBJDIR)/gtest_main.o
	$(GPP) -o $@ $^ $(LDFLAGS)

.PHONY: $(TEST_DB_EXEC)
$(TEST_DB_EXEC): $(TESTCASE_DB_OBJ) $(OBJDIR)/gtest.o $(OBJDIR)/gtest_main.o
	$(GPP) -o $@ $^ $(LDFLAGS)

.PHONY: $(TEST_UNICODE_EXEC)
$(TEST_UNICODE_EXEC): $(TESTCASE_UNICODE_OBJ) $(OBJDIR)/gtest.o $(OBJDIR)/gtest_main.o
	$(GPP) -o $@ $^ $(LDFLAGS)

.PHONY: $(TEST_GRAMMAR_EXEC)
$(TEST_GRAMMAR_EXEC): $(TESTCASE_GRAMMAR_OBJ) $(OBJDIR)/gtest.o $(OBJDIR)/gtest_main.o
	$(GPP) -o $@ $^ $(LDFLAGS)

.PHONY: $(TEST_SEARCH_EXEC)
$(TEST_SEARCH_EXEC): $(TESTCASE_SEARCH_OBJ) $(OBJDIR)/gtest.o $(OBJDIR)/gtest_main.o
	$(GPP) -o $@ $^ $(LDFLAGS)

.PHONY: $(TEST_NOTES_EXEC)
$(TEST_NOTES_EXEC): $(TESTCASE_NOTES_OBJ) $(OBJDIR)/gtest.o $(OBJDIR)/gtest_main.o
	$(GPP) -o $@ $^ $(LDFLAGS)

all: $(TESTS)

lua_unit_test:
	$(LUA) $(LUATESTDIR)/usernotes_test.lua

-include $(DEPS)

.PHONY: clean
clean:	
	$(RM) $(TESTS)
	$(RM) $(TESTCASE_UNICODE_OBJ) $(TESTCASE_DB_OBJ) $(TESTCASE_KANA_OBJ)
	$(RM) $(TESTCASE_GRAMMAR_OBJ) $(TESTCASE_SEARCH_OBJ)
	$(RM) $(OBJDIR)
	$(RM) *.gcov

