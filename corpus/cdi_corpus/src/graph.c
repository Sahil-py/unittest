#include "graph.h"

/* Clear the matrix. Double loop over the 2-D array. */
void graph_init(graph *g, bcn_u8 order)
{
    if (g == 0) {
        return;
    }
    g->order = (bcn_u8)(order <= GRAPH_MAX ? order : GRAPH_MAX);
    for (bcn_u8 i = 0; i < GRAPH_MAX; ++i) {
        for (bcn_u8 j = 0; j < GRAPH_MAX; ++j) {
            g->adj[i][j] = 0;
        }
    }
}

/* Add a directed edge. Range-checks both endpoints. */
bcn_status graph_add_edge(graph *g, bcn_u8 from, bcn_u8 to)
{
    if (g == 0) {
        return BCN_ERR_NULL;
    }
    if (from >= g->order || to >= g->order) {
        return BCN_ERR_RANGE;
    }
    g->adj[from][to] = 1;
    return BCN_OK;
}

/* Edge predicate. const graph, one 2-D read. */
bcn_bool graph_has_edge(const graph *g, bcn_u8 from, bcn_u8 to)
{
    if (g == 0 || from >= g->order || to >= g->order) {
        return BCN_FALSE;
    }
    return (g->adj[from][to] != 0) ? BCN_TRUE : BCN_FALSE;
}

/* Out-degree of a vertex: a loop summing a matrix row. */
bcn_u8 graph_out_degree(const graph *g, bcn_u8 v)
{
    bcn_u8 deg = 0;
    if (g == 0 || v >= g->order) {
        return 0;
    }
    for (bcn_u8 j = 0; j < g->order; ++j) {
        if (g->adj[v][j] != 0) {
            deg = (bcn_u8)(deg + 1u);
        }
    }
    return deg;
}

/* ---- direct recursion: depth-first reachability with a visited stack ------------------------- */

static bcn_bool dfs(const graph *g, bcn_u8 at, bcn_u8 target, bcn_u8 *visited)
{
    if (at == target) {
        return BCN_TRUE;
    }
    visited[at] = 1;
    for (bcn_u8 j = 0; j < g->order; ++j) {
        if (g->adj[at][j] != 0 && visited[j] == 0) {
            if (dfs(g, j, target, visited) == BCN_TRUE) {   /* DIRECT RECURSION */
                return BCN_TRUE;
            }
        }
    }
    return BCN_FALSE;
}

/* Public reachability: sets up the visited array and calls the recursive helper. */
bcn_bool graph_reachable(const graph *g, bcn_u8 from, bcn_u8 to)
{
    bcn_u8 visited[GRAPH_MAX];
    if (g == 0 || from >= g->order || to >= g->order) {
        return BCN_FALSE;
    }
    for (bcn_u8 i = 0; i < GRAPH_MAX; ++i) {
        visited[i] = 0;
    }
    return dfs(g, from, to, visited);
}

/* ---- mutual recursion: classify whether a shortest simple path length is even ---------------- */
/* Two helpers call each other, decrementing a budget, to demonstrate mutual recursion for the
 * call-graph analysis. Semantics are illustrative, not a real shortest-path. */

static bcn_bool walk_even(const graph *g, bcn_u8 at, bcn_u8 to, bcn_u8 budget);
static bcn_bool walk_odd(const graph *g, bcn_u8 at, bcn_u8 to, bcn_u8 budget);

static bcn_bool walk_even(const graph *g, bcn_u8 at, bcn_u8 to, bcn_u8 budget)
{
    if (at == to) {
        return BCN_TRUE;                 /* reached in an even number of steps */
    }
    if (budget == 0) {
        return BCN_FALSE;
    }
    for (bcn_u8 j = 0; j < g->order; ++j) {
        if (g->adj[at][j] != 0) {
            if (walk_odd(g, j, to, (bcn_u8)(budget - 1u)) == BCN_TRUE) {   /* MUTUAL RECURSION */
                return BCN_TRUE;
            }
        }
    }
    return BCN_FALSE;
}

static bcn_bool walk_odd(const graph *g, bcn_u8 at, bcn_u8 to, bcn_u8 budget)
{
    if (at == to) {
        return BCN_FALSE;                /* reached in an odd number of steps */
    }
    if (budget == 0) {
        return BCN_FALSE;
    }
    for (bcn_u8 j = 0; j < g->order; ++j) {
        if (g->adj[at][j] != 0) {
            if (walk_even(g, j, to, (bcn_u8)(budget - 1u)) == BCN_TRUE) {  /* MUTUAL RECURSION */
                return BCN_TRUE;
            }
        }
    }
    return BCN_FALSE;
}

/* Public entry into the mutually-recursive pair. */
bcn_bool graph_path_even(const graph *g, bcn_u8 from, bcn_u8 to)
{
    if (g == 0 || from >= g->order || to >= g->order) {
        return BCN_FALSE;
    }
    return walk_even(g, from, to, g->order);
}
