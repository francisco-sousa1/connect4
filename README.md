## Connect-4 Solver
# Goal
- Small project to learn about C and raylib
- Make a solver strong enough to beat me (which is not that hard)
# Implemented Features
- Bitboard representation of board state
- Bitwise operations for making moves and checking winners
- Negamax algorithm with alpha-beta pruning
- Transposition table (although very simple)
- Board visualization using raylib
# Limitations
- Connect4 is a solved game, however, my solver cannot fully solve it from the beginning
- Depth 20 on the first move takes about ~5 seconds on my machine and it speeds up after that
# Possible improvements
- Better move ordering
- Optimized transposition table
- Iterative deepening
- Null window search
- These techniques are all detailed in the guide that inspired this project by [Pascal Pons](http://blog.gamesolver.org/)
