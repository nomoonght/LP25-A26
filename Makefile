CC = gcc  
OBJ_DIR = obj
BIN_DIR = bin
EXEC = $(BIN_DIR)/prog
FLAGS = -Wall 
SRC = $(wildcard *.c)
OBJ = $(patsubst %.c, $(OBJ_DIR)/%.o, $(SRC))

$(EXEC): $(OBJ)
	mkdir -p $(BIN_DIR)
	$(CC) -o $@ $^
$(OBJ_DIR)/%.o: %.c
	mkdir -p $(OBJ_DIR)
	$(CC) -o $@ -c $<
clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)
