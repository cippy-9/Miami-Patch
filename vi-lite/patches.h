/* GTA VI 01.003.001 (PPSA01547). RVAs from the eboot base. Made by gen.py. */
struct pline { uint32_t rva; uint32_t n; const char *orig; const char *new_; };
struct pgroup { const char *name; int n; const struct pline *l; };
static const struct pline g0[] = {
  {0x9730ce, 1, "84", "80"},
  {0x9730f5, 1, "84", "80"},
};
static const struct pline g1[] = {
  {0x37cf7ef, 5, "e83ce0ffff", "c5f857c090"},
  {0x37cf932, 5, "e8f9deffff", "c5f857c090"},
};
static const struct pline g2[] = {
  {0x63cd689, 8, "c5f810054f842e07", "c5f810050f406503"},
  {0x63cd6a4, 8, "c5fa100550842e07", "c5fa100544b16303"},
  {0x63cd6b2, 9, "c5f8c60545842e074c", "c5f8c60535b163034c"},
  {0x63cd76e, 8, "c5fa1005de832e07", "c5fa10057ab06303"},
  {0x63cd77c, 9, "c5f8c605d3832e074c", "c5f8c6056bb063034c"},
};
static const struct pline g3[] = {
  {0x3f1b9db, 1, "02", "00"},
};
static const struct pline g4[] = {
  {0x973d9d, 4, "2c5e924b", "94ade917"},
  {0x973d83, 4, "2c5e924b", "94ade917"},
  {0x97323f, 23, "c4c17a1086f4010000c5f057c9c5f82ec10f87250b0000", "c5fa100521594b09e92f0b000090909090909090909090"},
};
static const struct pline g5[] = {
  {0x432c793, 9, "cccccccccccccccccc", "c7470801000000eb0f"},
  {0x432c7a0, 16, "e94be8ffffcccccccccccccccccccccc", "817f04a45f0e057502ebe8e940e8ffff"},
};
static const struct pline g6[] = {
  {0x51c878a, 2, "b102", "b100"},
};
static const struct pline g7[] = {
  {0x5f3ccce, 4, "10270000", "ffffff7f"},
};
static const struct pline g8[] = {
  {0x5c84d90, 1, "73", "eb"},
};
static const struct pgroup GROUPS[] = {
  {"No Vignette", 2, g0},
  {"No Motion Blur", 2, g1},
  {"No Dark Edges", 5, g2},
  {"No depth of field", 1, g3},
  {"No lens flare", 3, g4},
  {"Skip intro logos", 2, g5},
  {"Unlock hidden settings", 1, g6},
  {"Gore dead bodies", 1, g7},
  {"Explosion dismemberment", 1, g8},
};
