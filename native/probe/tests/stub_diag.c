// Link stub for the programs that take the seat (build_plugin.py's SEAT): seat.c tells the reports (diag.c) when a seat
// is taken, and the reports, with the game's state they read, are not part of these tests. test_coursevote counts the
// vote outcomes it hands on (diag_votes).
#include "../src/diag.h"

int diag_votes;

void diag_seated(void) {}
void diag_vote(void) { diag_votes++; }
