// The ready store and native timers own managed payloads between admissions.
static void heap_mark_reaction(tsheap_marker *marker,
                               const tsreaction *reaction);

static void heap_mark_job(tsheap_marker *marker, const tsjob *job) {
  switch (job->kind) {
  case JOB_CALLBACK: {
    const tscallback_job *callback = (const tscallback_job *)job;
    heap_mark_boxed(marker, callback->callback);
    for (uint64_t i = 0; i < callback->count; ++i)
      heap_mark_boxed(marker, callback->args[i]);
    break;
  }
  case JOB_WARNING: {
    const tswarning *warning = (const tswarning *)job;
    heap_mark_boxed(marker, warning->warning);
    heap_mark_raw(marker, warning->message);
    break;
  }
  case JOB_ADOPTION: {
    const tsadoption *adoption = (const tsadoption *)job;
    heap_mark_external(marker, sizeof *adoption);
    heap_mark_raw(marker, adoption->promise);
    heap_mark_boxed(marker, adoption->thenable);
    heap_mark_boxed(marker, adoption->then);
    break;
  }
  case JOB_IMPORT: {
    const tsimport_job *import = (const tsimport_job *)job;
    heap_mark_external(marker, sizeof *import);
    heap_mark_raw(marker, import->result);
    heap_mark_boxed(marker, import->value);
    break;
  }
  case JOB_REACTION:
    heap_mark_reaction(marker, (const tsreaction *)job);
    break;
  case JOB_FINALIZATION:
    // The cleanup queue does not keep a registry alive.
    break;
  }
}

static void heap_mark_jobs(tsheap_marker *marker, const tsjobs *queue) {
  for (const tsjob *job = queue->first; job; job = job->next)
    heap_mark_job(marker, job);
}

static void heap_mark_dispatch_roots(tsheap_marker *marker) {
  for (const tsworker_request *request = host_pending_workers; request;
       request = request->pending_next)
    for (size_t i = 0; i < request->retained_count; ++i)
      heap_mark_boxed(marker, request->retained[i]);
  const tsjobs *queues[] = {&next_ticks, &microtasks, &finalization_jobs};
  for (size_t i = 0; i < sizeof queues / sizeof *queues; ++i)
    heap_mark_jobs(marker, queues[i]);
  const tsrejections *rejections[] = {&unhandled_rejections,
                                      &handled_rejections};
  for (size_t i = 0; i < sizeof rejections / sizeof *rejections; ++i)
    for (const tsrejection *entry = rejections[i]->first; entry;
         entry = entry->next)
      if (!entry->cancelled)
        heap_mark_raw(marker, entry->promise);
  heap_mark_raw(marker, immediate_head);
  for (const tstimer_group *group = timer_groups; group; group = group->next)
    heap_mark_raw(marker, group->head);
  for (const tstimer *timer = known_timers; timer; timer = timer->known_next)
    heap_mark_raw(marker, timer);
}
