// A property assumption can depend on the same key at several holders.
typedef struct tswatchpoint tswatchpoint;

struct tswatchlink {
  tswatchlink *next;
  tswatchpoint *point;
};

struct tswatchpoint {
  tswatchlink first;
  tsstr *key;
  bool valid;
};

static void link_watchpoint(tsobject *holder, tswatchpoint *point,
                            tswatchlink *link) {
  *link = (tswatchlink){holder->properties.watchpoints, point};
  holder->properties.watchpoints = link;
}

static void watch_property(tsobject *holder, tsstr *key, tswatchpoint *point) {
  point->key = key;
  point->valid = true;
  link_watchpoint(holder, point, &point->first);
}

static void invalidate_property(tsobject *holder, tsstr *key) {
  for (tswatchlink *link = holder->properties.watchpoints; link;
       link = link->next) {
    tswatchpoint *point = link->point;
    if (point->valid && (!key || str_eq(point->key, key)))
      point->valid = false;
  }
}

static void watch_absent_property(tsv root, tsstr *key, tswatchpoint *point) {
  // Only ordinary objects guarantee that a property can be proved absent
  // through slot inspection and stay absent until a watched write.
  for (tsv current = root; current != TSV_NULL;) {
    if (!is_object(current))
      return;
    tsobject *obj = as_object(current);
    if (obj->header.kind != TSV_HEAP_OBJECT ||
        own_index(obj, key) != UINT32_MAX)
      return;
    current = obj->properties.prototype;
  }
  tsobject *holder = as_object(root);
  watch_property(holder, key, point);
  for (tsv current = holder->properties.prototype; current != TSV_NULL;) {
    tsobject *obj = as_object(current);
    tswatchlink *link = heap_alloc(sizeof *link);
    link_watchpoint(obj, point, link);
    current = obj->properties.prototype;
  }
}
