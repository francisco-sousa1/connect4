#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include "raylib.h"

#define WIDTH 900
#define HEIGHT 700

#define COLUMNS 7
#define ROWS 6
#define STRIDE (ROWS + 1)

#define INF 1000000000

#define BOTTOM_MASK(col) (1ULL << (col * STRIDE))
#define TOP_MASK(col) (1ULL << (((col) * STRIDE) + ROWS - 1))

#define TT_SIZE 8388593

struct {
    uint64_t board;
    uint64_t opponent_pieces;
    int moves_played;
    int current_player;
    int last_col_played;
} typedef board;

struct {
    uint64_t key;
    int value;
    int depth;
    char used;
} typedef TTEntry;

TTEntry tt[TT_SIZE];
double tt_matches = 0;
double tt_lookups = 0;
double tt_inserts = 0;

/* --------------- Transposition Table --------------- */
uint64_t position_key(board *b) {
    return b->board + b->opponent_pieces;
}

int tt_index(uint64_t key) {
    return key % TT_SIZE;
}

int tt_get(uint64_t key, int depth, int *value) {
    tt_lookups++;
    int index = tt_index(key);

    if(tt[index].used &&
        tt[index].key == key &&
        tt[index].depth >= depth) {
            *value = tt[index].value;
            tt_matches++;
            return 1;
    }
    return 0;
}

void tt_put(uint64_t key, int depth, int value) {
    int index = tt_index(key);
    if(!tt[index].used || depth >= tt[index].depth) {
        tt[index].used = 1;
        tt[index].key = key;
        tt[index].depth = depth;
        tt[index].value = value;
        tt_inserts++;
    }
}

void print_tt_stats() {
    printf("TT Inserts: %f\n", tt_inserts);
    printf("TT Lookups: %f\n", tt_lookups);
    printf("TT Matches: %f (%f%%)\n", tt_matches, tt_matches / tt_lookups * 100);
}

/* --------------- Board Operations --------------- */
board new_board() {
    board b = {0, 0, 0, 0, -1};
    return b;
}

/* Assumption column must be [0, 6] */
int is_legal(board *b, int column) {
    return (TOP_MASK(column) & b->board) == 0;
}

/* Assumption column must be [0, 6] */
void play(board *b, int column) {
    b->board |= b->board + BOTTOM_MASK(column);
    b->opponent_pieces ^= b->board;
    b->current_player = (b->current_player + 1) % 2;
    b->last_col_played = column;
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
    uint64_t current_player = b->board ^ b->opponent_pieces;
    printf("+---+---+---+---+---+---+---+\n");
    for(int i = ROWS - 1; i >= 0; i--) {
        printf("| ");
        for(int j = 0; j < COLUMNS; j++) {
            int shift = (j * STRIDE) + i;
            uint64_t mask = 1ULL << shift;
            if(current_player & mask) {
                printf("%c | ", pieces[b->current_player]);
            } else if (b->opponent_pieces & mask) {
                printf("%c | ", pieces[(b->current_player + 1) % 2]);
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

int winning_score(board *b) {
    return (ROWS * COLUMNS + 1 - b->moves_played) / 2;
}

int winning_move(board *b) {
    for (int col = 0; col < COLUMNS; col++) {
        if (!is_legal(b, col)) continue;

        board previous = *b;

        play(b, col);

        int wins = check_winner(b->opponent_pieces);

        *b = previous;

        if (wins) {
            return col;
        }
    }

    return -1;
}

/* --------------- Search --------------- */
int negamax(board *b, int depth, int alpha, int beta) {
    if(check_winner(b->opponent_pieces)) return -winning_score(b);
    if (board_full(b)) return 0;
    if(depth == 0) return 0;

    int win = winning_move(b);
    if(win != -1) {
        return winning_score(b) + 1;
    }

    uint64_t key = position_key(b);
    int cached;
    if(tt_get(key, depth, &cached)) return cached;

    int order[COLUMNS] = {3, 2, 4, 1, 5, 0, 6};
    int og_alpha = alpha;
    for(int k = 0; k < COLUMNS; k++) {
        int i = order[k];

        if(!is_legal(b, i)) continue;

        board previous = *b;
        play(b, i);
        int score = -negamax(b, depth - 1, -beta, -alpha);
        *b = previous;

        if(score > alpha) {
            alpha = score;
        }

        if(alpha >= beta) {
            break;
        }
    }

    if(alpha > og_alpha && alpha < beta) {
        tt_put(key, depth, alpha);
    }

    return alpha;
}

int best_move(board *b, int depth) {
    if(b->moves_played == 0) return 3;

    int order[COLUMNS] = {3, 2, 4, 1, 5, 0, 6};
    int move = -1;
    int alpha = -INF;
    int beta = INF;
    clock_t begin = clock();
    for(int k = 0; k < COLUMNS; k++) {
        int i = order[k];
        if(!is_legal(b, i)) continue;

        board previous = *b;
        play(b, i);
        int score = -negamax(b, depth - 1, -beta, -alpha);
        *b = previous;

        if(score > alpha) {
            alpha = score;
            move = i;
        }
    }
    clock_t end = clock();
    printf("Position analyzed! Best score: %d. Best move: %d. Took %f seconds\n", alpha, move, (double)(end - begin) / CLOCKS_PER_SEC);
    return move;
}

/* --------------- Drawing functions --------------- */
void draw_cell(int x, int y, Color c) {
    DrawRectangle(x, y, 100, 100, DARKBLUE); 
    DrawCircle(x + 50, y + 50, 46, c);
}

void draw_board(board *b) {
    Color colors[2] = {YELLOW, RED};
    uint64_t current_player = b->board ^ b->opponent_pieces;
    for(int i = ROWS - 1; i >= 0; i--) {
        for(int j = 0; j < COLUMNS; j++) {
            int shift = (j * STRIDE) + i;
            uint64_t mask = 1ULL << shift;
            if(current_player & mask) {
                draw_cell(100 + j * 100, 50 + (ROWS - 1 - i) * 100, colors[b->current_player]);
            } else if (b->opponent_pieces & mask) {
                draw_cell(100 + j * 100, 50 + (ROWS - 1 - i) * 100, colors[(b->current_player + 1) % 2]);
            } else {
                draw_cell(100 + j * 100, 50 + (ROWS - 1 - i) * 100, BLACK);
            }
        }
    }
}

int main() {
    srand(time(NULL));
    board _b = new_board();
    board *b = &_b;
    int depth = 20;
    int human = 0;

    InitWindow(WIDTH, HEIGHT, "Connect 4");
    SetTargetFPS(60);
    Vector2 mouse;
    while(!WindowShouldClose()) {
        BeginDrawing();
        ClearBackground(BLACK);
        draw_board(b);
        EndDrawing();

        // Ignore everything and keep drawing board if the game is over
        int game_over = check_winner(b->opponent_pieces) || board_full(b);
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
            play(b, best_move(b, depth));
        }  
    }

    CloseWindow();
    return 0;
}