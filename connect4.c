#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <string.h>
#include "raylib.h"

#define WIDTH 900
#define HEIGHT 700

#define COLUMNS 7
#define ROWS 6
#define STRIDE (ROWS + 1)

#define MAX_SCORE (COLUMNS * ROWS + 1) / 2 - 3
#define MIN_SCORE -(COLUMNS * ROWS) / 2 + 3

#define INF 1000000000

#define BOTTOM_MASK(col) (1ULL << (col * STRIDE))
#define TOP_MASK(col) (1ULL << (((col) * STRIDE) + ROWS - 1))

#define TT_SIZE 14913079 // ~ 128MB (If my math is right lol)

#define BOOK_SIZE 8388608

#define INVALID_MOVE -1000

struct {
    uint64_t m;
    int score;
} typedef move;

struct {
    uint64_t board;
    uint64_t current_pieces;
    int moves_played;
    int current_player;
} typedef board;

struct {
    uint64_t key;
    uint8_t value;
} typedef TTEntry;


TTEntry tt[TT_SIZE];
double tt_matches = 0;
double tt_lookups = 0;
double tt_inserts = 0;

typedef struct {
    uint8_t width;
    uint8_t height;
    uint8_t depth;
    uint8_t key_bytes;
    uint8_t value_bytes;
    uint8_t log_size;

    uint64_t size;

    uint8_t *keys;
    uint8_t *values;
} PonsBook;


/* --------------- Transposition Table --------------- */
uint64_t position_key(board *b) {
    return b->current_pieces + b->board;
}

int tt_index(uint64_t key) {
    return key % TT_SIZE;
}

void tt_reset() {
    for(int i = 0; i < TT_SIZE; i++) {
        tt[i].key = 0;
        tt[i].value = 0;
    }
}

void tt_put(uint64_t key, uint8_t val) {
    unsigned int i = tt_index(key);
    tt[i].key = key;
    tt[i].value = val;
}

uint8_t tt_get(uint64_t key) {
    unsigned int i = tt_index(key);
    if(tt[i].key == key) {
        return tt[i].value;
    } else {
        return 0;
    }
}

void print_tt_stats() {
    printf("TT Inserts: %f\n", tt_inserts);
    printf("TT Lookups: %f\n", tt_lookups);
    printf("TT Matches: %f (%f%%)\n", tt_matches, tt_matches / tt_lookups * 100);
}

/* --------------- Board Operations --------------- */
void partial_key3(uint64_t *key, board *b, int col) {
    uint64_t pos = 1ULL << (col * STRIDE);
    while(pos & b->board) {
        *key *= 3;
        if(pos & b->current_pieces) *key += 1;
        else *key += 2;
        pos <<= 1;
    }
    *key *= 3;
}

uint64_t key3(board *b) {
    uint64_t key_forward = 0;
    for(int i = 0; i < COLUMNS; i++) partial_key3(&key_forward, b, i);

    uint64_t key_reverse = 0;
    for(int i = COLUMNS; i--;) partial_key3(&key_reverse, b, i);

    return key_forward < key_reverse ? key_forward / 3 : key_reverse / 3;
}

board new_board() {
    board b = {0, 0, 0, 0};
    return b;
}

/* Assumption column must be [0, 6] */
int is_legal(board *b, int column) {
    return (TOP_MASK(column) & b->board) == 0;
}

/* Assumption column must be [0, 6] */
void play(board *b, int column) {
    b->current_pieces ^= b->board;
    b->board |= b->board + BOTTOM_MASK(column);
    b->current_player ^= 1;
    b->moves_played++;
}

void play_bitmap(board *b, uint64_t m) {
    b->current_pieces ^= b->board;
    b->board |= m;
    b->current_player ^= 1;
    b->moves_played++;
}

void print_bb(uint64_t bb) {
    printf("+---+---+---+---+---+---+---+\n");
    for(int i = ROWS - 1; i >= 0; i--) {
        printf("| ");
        for(int j = 0; j < COLUMNS; j++) {
            int shift = (j * STRIDE) + i;
            uint64_t mask = 1ULL << shift;
            if(bb & mask) {
                printf("1 | ");
            } else {
                printf("0 | ");
            }
        }
        printf("\n+---+---+---+---+---+---+---+\n");
    }
}

void print_board(board *b) {
    char pieces[2] = {'X', 'O'};
    uint64_t opponent_player = b->board ^ b->current_pieces;
    printf("+---+---+---+---+---+---+---+\n");
    for(int i = ROWS - 1; i >= 0; i--) {
        printf("| ");
        for(int j = 0; j < COLUMNS; j++) {
            int shift = (j * STRIDE) + i;
            uint64_t mask = 1ULL << shift;
            if(opponent_player & mask) {
                printf("%c | ", pieces[(b->current_player ^ 1)]);
            } else if (b->current_pieces & mask) {
                printf("%c | ", pieces[b->current_player]);
            } else {
                printf("  | ");
            }
        }
        printf("\n+---+---+---+---+---+---+---+\n");
    }
    printf("  0   1   2   3   4   5   6\n");
}

int check_winner(uint64_t pos) {
    // Horizontal
    uint64_t m = pos & (pos >> STRIDE);
    if(m & (m >> (2 * STRIDE))) return 1;

    // Vertical
    m = pos & (pos >> 1);
    if(m & (m >> 2)) return 1;

    // Diagonal 1
    m = pos & (pos >> (ROWS));
    if(m & (m >> (2 * (ROWS)))) return 1;

    // Diagonal 2
    m = pos & (pos >> (ROWS + 2));
    if(m & (m >> (2 * (ROWS + 2)))) return 1;

    return 0;
}

int board_full(board *b) {
    return b->moves_played >= ROWS*COLUMNS;
}

uint64_t possible_moves(board *b) {
    return (b->board + 0x40810204081ULL) & 0xFDFBF7EFDFBF;
}

uint64_t compute_winning_position(uint64_t position, uint64_t mask) {
    // Check for 3 in a row
    // Vertical
    uint64_t r = (position << 1) & (position << 2) & (position << 3);

    //Horizontal
    uint64_t p = (position << (STRIDE)) & (position << 2*(STRIDE)); // _XX
    r |= p & (position << 3*(STRIDE)); // _XXX
    r |= p & (position >> (STRIDE)); // X_XX
    p >>= 3*STRIDE; 
    r |= p & (position << STRIDE); // XX_X
    r |= p & (position >> 3*STRIDE); // XXX_

    //Diagonal 1
    p = (position << ROWS) & (position << 2*ROWS); 
    r |= p & (position << 3 * ROWS); 
    r |= p & (position >> ROWS);
    p >>= 3*ROWS;
    r |= p & (position << ROWS);
    r |= p & (position >> 3 * ROWS);

    //Diagonal 2
    p = (position << ROWS+2) & (position << 2*(ROWS+2)); 
    r |= p & (position << 3 * (ROWS+2)); 
    r |= p & (position >> (ROWS+2));
    p >>= 3*(ROWS+2);
    r |= p & (position << (ROWS+2));
    r |= p & (position >> 3 * (ROWS+2));

    // & r with empty squares so we know which 3 wins aren't blocked
    // empty squares = board mask xor board pieces (where board mask is 1s in every valid cell) results in 1s in empty cells and 0s in occupied cells
    return r & (0xFDFBF7EFDFBF ^ mask);
}

uint64_t opponent_winning_position(board *b) {
    return compute_winning_position(b->current_pieces ^ b->board, b->board);
}

uint64_t non_losing_moves(board *b) {
    uint64_t possible_mask = possible_moves(b);
    uint64_t opponent_win = opponent_winning_position(b);
    uint64_t forced_moves = possible_mask & opponent_win;
    if(forced_moves) {
        if(forced_moves & (forced_moves - 1)) {
            return 0; // Opponent has 2 winning moves and u cannot stop him
        } else {
            possible_mask = forced_moves;
        }
    }
    return possible_mask & ~(opponent_win >> 1); // Avoids playing below an opponent win
}

uint64_t column_mask(int col) {
    return ((1ULL << ROWS) - 1) << col * STRIDE;
}

int can_win(board *b) {
    return (compute_winning_position(b->current_pieces, b->board) & possible_moves(b)) > 0;
}

int is_winning_move(board *b, int col) {
    return (compute_winning_position(b->current_pieces, b->board) & possible_moves(b) & column_mask(col)) > 0;
}

unsigned int popcount(uint64_t m) {
    unsigned int c = 0;
    for(c = 0; m; c++) m &= m - 1;
    return c;
} 

int move_score(uint64_t move, board *b) {
    return popcount(compute_winning_position(b->current_pieces | move, b->board));
}



/* --------------- Book Moves --------------- */
uint64_t read_partial_key(uint8_t *p, int bytes) {
    uint64_t key = 0;

    for (int i = 0; i < bytes; i++) {
        key |= ((uint64_t)p[i]) << (8 * i);
    }

    return key;
}

uint64_t partial_key_mask(int bytes) {
    if (bytes >= 8) return UINT64_MAX;
    return (1ULL << (8 * bytes)) - 1;
}

int pons_book_get(PonsBook *book, board *b, int *score) {
    if (b->moves_played > book->depth) {
        return 0;
    }

    uint64_t key = key3(b);
    uint64_t index = key % book->size;

    uint8_t *key_ptr = book->keys + index * book->key_bytes;
    uint64_t stored_partial = read_partial_key(key_ptr, book->key_bytes);

    uint64_t expected_partial = key & partial_key_mask(book->key_bytes);
    
    if (stored_partial != expected_partial) {
        return 0;
    }

    uint8_t encoded = book->values[index];

    if (encoded == 0) {
        return 0;
    }

    *score = (int)encoded + MIN_SCORE - 1;
    return 1;
}

int is_prime(uint64_t n) {
    if (n < 2) return 0;
    if (n % 2 == 0) return n == 2;

    for (uint64_t d = 3; d * d <= n; d += 2) {
        if (n % d == 0) return 0;
    }

    return 1;
}

uint64_t next_prime(uint64_t n) {
    while (!is_prime(n)) n++;
    return n;
}

int load_pons_book(const char *filename, PonsBook *book) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        perror("fopen");
        return 0;
    }

    if (fread(&book->width, 1, 1, f) != 1 ||
        fread(&book->height, 1, 1, f) != 1 ||
        fread(&book->depth, 1, 1, f) != 1 ||
        fread(&book->key_bytes, 1, 1, f) != 1 ||
        fread(&book->value_bytes, 1, 1, f) != 1 ||
        fread(&book->log_size, 1, 1, f) != 1) {
        fclose(f);
        return 0;
    }

    if (book->width != COLUMNS || book->height != ROWS) {
        fprintf(stderr, "Invalid board size in book: %u x %u\n",
                book->width, book->height);
        fclose(f);
        return 0;
    }

    if (book->value_bytes != 1) {
        fprintf(stderr, "Unsupported value size: %u\n", book->value_bytes);
        fclose(f);
        return 0;
    }

    if (book->key_bytes != 1 &&
        book->key_bytes != 2 &&
        book->key_bytes != 4) {
        fprintf(stderr, "Unsupported key size: %u\n", book->key_bytes);
        fclose(f);
        return 0;
    }

    book->size = next_prime(1ULL << book->log_size);

    book->keys = malloc(book->size * book->key_bytes);
    book->values = malloc(book->size * book->value_bytes);

    if (!book->keys || !book->values) {
        fprintf(stderr, "malloc failed\n");
        fclose(f);
        return 0;
    }

    if (fread(book->keys, book->key_bytes, book->size, f) != book->size ||
        fread(book->values, book->value_bytes, book->size, f) != book->size) {
        fprintf(stderr, "Failed to read book tables\n");
        fclose(f);
        return 0;
    }

    fclose(f);

     printf("Loaded Pons book: %ux%u depth=%u key_bytes=%u value_bytes=%u log_size=%u size=%llu\n",
           book->width,
           book->height,
           book->depth,
           book->key_bytes,
           book->value_bytes,
           book->log_size,
           (unsigned long long)book->size);
    return 1;
}


/* --------------- Search --------------- */
double nodes = 0;

int negamax(board *b, int alpha, int beta, PonsBook *book) {
    nodes++;
    
    uint64_t next_moves = non_losing_moves(b);
    if(next_moves == 0) {
        return -(COLUMNS*ROWS - b->moves_played)/2;
    }

    if(b->moves_played >= COLUMNS * ROWS - 2) return 0;

    int min = -(COLUMNS * ROWS - 2 - b->moves_played) / 2;
    if(alpha < min) {
        alpha = min;
        if(alpha >= beta) return alpha;
    }

    int max = (COLUMNS * ROWS - 1 - b->moves_played) / 2;
    if(beta > max) {
        beta = max;
        if(alpha >= beta) return beta;
    }

    if(b->moves_played <= book->depth) {
        int book_score;
        if (pons_book_get(book, b, &book_score)) {
            return book_score;
        }
    }

    uint64_t key = position_key(b);
    int val = tt_get(key);
    if(val) {
        if(val > MAX_SCORE - MIN_SCORE + 1) {
            min = val + 2*MIN_SCORE - MAX_SCORE - 2;
            if(alpha < min) {
                alpha = min;                     // there is no need to keep alpha below our min possible score.
                if(alpha >= beta) return alpha;  // prune the exploration if the [alpha;beta] window is empty.
            }
        } else {
            max = val + MIN_SCORE - 1;
            if(beta > max) {
                beta = max;
                if(alpha >= beta) return beta;
            }
        }
    }

    int og_order[COLUMNS] = {3, 2, 4, 1, 5, 0, 6};
    move order[COLUMNS];
    int size = 0;

    for(int i = COLUMNS; i--;) {
        uint64_t move = next_moves & column_mask(og_order[i]);
        if(move) {
            int score = move_score(move, b);
            int pos = size++;
            for(; pos && order[pos - 1].score > score; --pos) order[pos] = order[pos - 1];
            order[pos].m = move;
            order[pos].score = score;
        }
    }

    for(int i = size; i--;) {
        board previous = *b;
        play_bitmap(b, order[i].m);
        int score = -negamax(b, -beta, -alpha, book);
        *b = previous;
        
        if(score >= beta) {
            tt_put(key, score + MAX_SCORE - 2*MIN_SCORE + 2);
            return score; // Found a move better than what we were looking for
        }
        if(score > alpha) alpha = score; // Redeuce the window for next exploration as we only need to search a position that is better than the best so far
    }

    tt_put(key, alpha - MIN_SCORE + 1);
    return alpha;
}

int solve(board *b, PonsBook *book) {
    if(can_win(b)) return (COLUMNS * ROWS + 1 - b->moves_played) / 2;
    int min = -(COLUMNS * ROWS - b->moves_played) / 2;
    int max = (COLUMNS * ROWS + 1 - b->moves_played) / 2;
    while(min < max) {
        int med = min + (max - min) / 2;
        if(med <= 0 && min/2 < med) med = min/2;
        else if(med >= 0 && max/2 > med) med = max/2;

        int r = negamax(b, med, med+1, book);
        if(r <= med) max = r;
        else min = r;
    }

    return min;
}

void analyze(board *b, int results[COLUMNS], PonsBook *book) {
    for(int i = 0; i < COLUMNS; i++) {
        if(is_legal(b, i)) {
            if(is_winning_move(b, i)) results[i] = (COLUMNS * ROWS + 1 - b->moves_played) / 2;
            else {
                board previous = *b;
                play(&previous, i);
                results[i] = -solve(&previous, book);
            }
        } else {
            results[i] = INVALID_MOVE;
        }
    }
}

int best_move(board *b, PonsBook *book) {
    if(b->moves_played == 0) return 3;
    int order[COLUMNS] = {3, 2, 4, 1, 5, 0, 6};
    int col = -1;
    int max = -INF;
    clock_t begin = clock();
    for(int i = 0; i < COLUMNS; i++) {
        int c = order[i];
        if(!is_legal(b, c)) continue;

        int score;
        if(is_winning_move(b, c)) {
            score = (COLUMNS * ROWS + 1 - b->moves_played) / 2;
        } else {
            board previous = *b;
            play(&previous, c);
            score = -solve(&previous, book);
        }

        printf("Col: %d | Score: %d\n", c, score);

        if(score > max) {
            max = score;
            col = c;
        }
    }
    clock_t end = clock();

    printf("Best move: %d | Time taken: %f\n", col, (double)(end - begin) / CLOCKS_PER_SEC);
    return col;
}


/* --------------- Drawing functions --------------- */
void draw_cell(int x, int y, Color c) {
    DrawRectangle(x, y, 100, 100, DARKBLUE); 
    DrawCircle(x + 50, y + 50, 46, c);
}

void draw_board(board *b) {
    Color colors[2] = {YELLOW, RED};
    uint64_t opponent_player = b->board ^ b->current_pieces;
    for(int i = ROWS - 1; i >= 0; i--) {
        for(int j = 0; j < COLUMNS; j++) {
            int shift = (j * STRIDE) + i;
            uint64_t mask = 1ULL << shift;
            if(opponent_player & mask) {
                draw_cell(100 + j * 100, 50 + (ROWS - 1 - i) * 100, colors[(b->current_player ^ 1)]);
            } else if (b->current_pieces & mask) {
                draw_cell(100 + j * 100, 50 + (ROWS - 1 - i) * 100, colors[b->current_player]);
            } else {
                draw_cell(100 + j * 100, 50 + (ROWS - 1 - i) * 100, BLACK);
            }
        }
    }
}


/* --------------- Testing functions --------------- */
int test(char *test_path, PonsBook* book, int verbose) {
    FILE *f = fopen(test_path, "r");
    if (!f) {
        perror("fopen");
        return 0;
    }

    char play_buffer[256];
    int score_buffer;
    int current_test = 0;

    printf("------ Running test: %s ------\n", test_path);

    while(fscanf(f, "%s %d", play_buffer, &score_buffer) == 2) {
        current_test += 1;
        board _b = new_board();
        board *b = &_b;
        for(int i = 0; i < 256; i++) {
            if(play_buffer[i] == '\0') break;

            int col = play_buffer[i] - '0';
            play(b, col - 1);
        }

        int score = solve(b, book);
        if(score != score_buffer) {
            if(verbose) printf("[%d/1000] Test Failed: Expected %d Got %d\n", current_test, score_buffer, score);
            return 0;
        } else {
            if(verbose) printf("[%d/1000] Test Passed!\n", current_test);
        }
    }

    fclose(f);
    return 1;
}

void run_tests(PonsBook *book) {
    if(!test("input/Test_L3_R1", book, 0)) printf("Error running test: input/Test_L3_R1");
    if(!test("input/Test_L2_R1", book, 0)) printf("Error running test: input/Test_L2_R1");
    if(!test("input/Test_L2_R2", book, 0)) printf("Error running test: input/Test_L2_R2");
    if(!test("input/Test_L1_R1", book, 0)) printf("Error running test: input/Test_L1_R1");
    if(!test("input/Test_L1_R2", book, 0)) printf("Error running test: input/Test_L1_R2");
    if(!test("input/Test_L1_R3", book, 0)) printf("Error running test: input/Test_L1_R3");
}


/* --------------- Main Program --------------- */
int main() {
    srand(time(NULL));
    board _b = new_board();
    board *b = &_b;
    PonsBook _book;
    PonsBook *book = &_book;
    load_pons_book("7x6.book", book);

    InitWindow(WIDTH, HEIGHT, "Connect 4");
    SetTargetFPS(60);
    Vector2 mouse;

    int human;
    printf("Human Player: ");
    if(scanf("%d", &human) != 1) {
        perror("Error reading input\n");
        return 1;
    }
    while(human != 0 && human != 1) {
        printf("Human Player: ");
        if(scanf("%d", &human) != 1) {
            perror("Error reading input\n");
            return 1;
        }
    }

    while(!WindowShouldClose()) {
        BeginDrawing();
        ClearBackground(BLACK);
        draw_board(b);
        EndDrawing();
        
        // Ignore everything and keep drawing board if the game is over
        int game_over = check_winner(b->board ^ b->current_pieces) || board_full(b);
        if(game_over) continue;
        
        if(IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && b->current_player == human) {
            mouse = GetMousePosition();
            if(mouse.x < 100 || mouse.x > 800 || mouse.y < 50 || mouse.y > 650) continue;
            int column = (mouse.x - 100) / 100;
            printf("Selected collumn: %d\n", column);
            if(is_legal(b, column)) {
                play(b, column);      
            }
        } else if(b->current_player != human) {
            play(b, best_move(b, book));
        }  
    }
    
    CloseWindow();
    return 0;
}