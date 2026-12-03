// Included only by instrumented runtimes. Site indices are stable across
// table growth and live in side metadata alongside the layout byte.
typedef struct {
  const char *name;
  tsheap_layout layout;
  unsigned placement;
  size_t allocated, allocated_bytes, pending, peak, live_bytes, observed_bytes;
  size_t deaths, same_turn, deaths_after_turn;
} tsheap_census_site;

typedef struct {
  size_t site, bytes, turn;
} tsheap_census_slot;

static _Thread_local tsheap_census_site *census_sites;
static _Thread_local size_t *census_site_table;
static _Thread_local size_t census_sites_used, census_site_capacity;
static _Thread_local size_t census_turn, census_samples, census_native_bytes;
static _Thread_local size_t census_source_slot;
static _Thread_local uint64_t *census_edges;
static _Thread_local size_t census_edges_used, census_edge_capacity;

static size_t census_hash(uint64_t key) {
  key ^= key >> 33;
  key *= UINT64_C(0xff51afd7ed558ccd);
  key ^= key >> 33;
  return (size_t)key;
}

static size_t census_site_bucket(const char *name, tsheap_layout layout,
                                 unsigned placement) {
  size_t index = census_hash((uintptr_t)name ^ ((uint64_t)placement << 8) ^
                             (uint64_t)layout) &
                 (census_site_capacity - 1);
  while (census_site_table[index]) {
    const tsheap_census_site *site =
        &census_sites[census_site_table[index] - 1];
    if (site->name == name && site->layout == layout &&
        site->placement == placement)
      break;
    index = (index + 1) & (census_site_capacity - 1);
  }
  return index;
}

static size_t census_find_site(const char *name, tsheap_layout layout,
                               unsigned placement) {
  if (census_sites_used * 2 >= census_site_capacity) {
    census_site_capacity = census_site_capacity ? census_site_capacity * 2 : 64;
    if (census_site_capacity > UINT32_MAX / 2)
      fatal("heap census site table exhausted");
    free(census_site_table);
    census_site_table =
        xcalloc(census_site_capacity, sizeof *census_site_table);
    census_sites =
        xrealloc(census_sites, census_site_capacity * sizeof *census_sites);
    for (size_t i = 0; i < census_sites_used; ++i) {
      const tsheap_census_site *site = &census_sites[i];
      census_site_table[census_site_bucket(site->name, site->layout,
                                           site->placement)] = i + 1;
    }
  }
  size_t bucket = census_site_bucket(name, layout, placement);
  if (census_site_table[bucket])
    return census_site_table[bucket];
  census_sites[census_sites_used++] = (tsheap_census_site){
      .name = name, .layout = layout, .placement = placement};
  census_site_table[bucket] = census_sites_used;
  return census_sites_used;
}

static void census_record_edge(uint64_t edge) {
  size_t index = census_hash(edge) & (census_edge_capacity - 1);
  while (census_edges[index] && census_edges[index] != edge)
    index = (index + 1) & (census_edge_capacity - 1);
  if (!census_edges[index]) {
    census_edges[index] = edge;
    ++census_edges_used;
  }
}

static void census_visit_site(const tsheap_census_slot *slot, bool marked) {
  if (!marked)
    census_sites[slot->site - 1].observed_bytes += slot->bytes;
  if (!census_source_slot)
    return;
  if (census_edges_used * 2 >= census_edge_capacity) {
    size_t old_capacity = census_edge_capacity;
    uint64_t *old = census_edges;
    census_edge_capacity = old_capacity ? old_capacity * 2 : 64;
    if (census_edge_capacity > SIZE_MAX / sizeof *census_edges)
      fatal("heap census edge table exhausted");
    census_edges = xcalloc(census_edge_capacity, sizeof *census_edges);
    census_edges_used = 0;
    for (size_t i = 0; i < old_capacity; ++i)
      if (old[i])
        census_record_edge(old[i]);
    free(old);
  }
  census_record_edge((uint64_t)census_source_slot << 32 | slot->site);
}

static void census_start_sample(void) {
  ++census_samples;
  for (size_t i = 0; i < census_sites_used; ++i)
    census_sites[i].observed_bytes = 0;
}

static void census_retire(const tsheap_census_slot *slot) {
  tsheap_census_site *site = &census_sites[slot->site - 1];
  --site->pending;
  site->live_bytes -= slot->bytes;
  ++site->deaths;
  if (slot->turn == census_turn)
    ++site->same_turn;
  else
    ++site->deaths_after_turn;
}

static void census_report(void) {
  fprintf(stderr, "tsllvm census samples=%zu turns=%zu native_bytes=%zu\n",
          census_samples, census_turn, census_native_bytes);
  for (size_t i = 0; i < census_sites_used; ++i) {
    const tsheap_census_site *site = &census_sites[i];
    if (!site->allocated)
      continue;
    fprintf(stderr,
            "tsllvm census site=%zu layout=%u class=%u count=%zu bytes=%zu "
            "live=%zu pending=%zu peak=%zu deaths=%zu same_turn=%zu "
            "after_turn=%zu name=%s\n",
            i + 1, (unsigned)site->layout, site->placement, site->allocated,
            site->allocated_bytes, site->observed_bytes, site->live_bytes,
            site->peak, site->deaths, site->same_turn, site->deaths_after_turn,
            site->name);
  }
  for (size_t i = 0; i < census_edge_capacity; ++i)
    if (census_edges[i])
      fprintf(stderr, "tsllvm census edge=%u:%u\n",
              (unsigned)(census_edges[i] >> 32), (unsigned)census_edges[i]);
}
