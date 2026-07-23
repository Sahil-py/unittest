/* graph.h - a small fixed-size directed graph over an adjacency matrix.
 *
 * Exercises: a 2-D array member, DIRECT RECURSION (depth-first reachability), and MUTUAL RECURSION
 * (two helpers that call each other while classifying path parity).
 */
#ifndef BEACON_GRAPH_H
#define BEACON_GRAPH_H

#include "beacon_types.h"

#define GRAPH_MAX 8u

typedef struct {
    bcn_u8  adj[GRAPH_MAX][GRAPH_MAX];   /* 2-D array: adj[i][j] != 0 means edge i->j */
    bcn_u8  order;                       /* number of live vertices, <= GRAPH_MAX */
} graph;

void     graph_init(graph *g, bcn_u8 order);
bcn_status graph_add_edge(graph *g, bcn_u8 from, bcn_u8 to);
bcn_bool graph_has_edge(const graph *g, bcn_u8 from, bcn_u8 to);
bcn_bool graph_reachable(const graph *g, bcn_u8 from, bcn_u8 to);
bcn_u8   graph_out_degree(const graph *g, bcn_u8 v);
bcn_bool graph_path_even(const graph *g, bcn_u8 from, bcn_u8 to);

#endif /* BEACON_GRAPH_H */
