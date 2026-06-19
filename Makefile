connect4: connect4.c
	gcc -o connect4 -g connect4.c -lraylib -lGL -lm -lpthread -ldl -lrt -lX11 -O3

clean:
	rm connect4