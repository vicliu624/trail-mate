// One visitor identity can reconnect many times without queuing many signed
// announces. Initial discovery is immediate; later attempts are coalesced.
export const VISITOR_ANNOUNCE_MIN_MS = 60000;
export const VISITOR_ANNOUNCE_JITTER_MS = 5000;

export function createVisitorAnnouncements({send, isReady, now = () => performance.now(),
  random = Math.random, setTimer = setTimeout, clearTimer = clearTimeout}) {
  let stopped = false, requested = false, running = false, timer = null;
  let attempted = false, due = 0, generation = 0;
  const clear = () => { if (timer !== null) clearTimer(timer); timer = null; };
  function schedule() {
    if (stopped || running || !requested || !isReady() || timer !== null) return;
    const delay = attempted ? Math.max(0, due - now()) : 0;
    if (delay === 0) void run();
    else timer = setTimer(run, delay);
  }
  async function run() {
    timer = null;
    if (stopped || running || !requested || !isReady()) return;
    running = true;
    requested = false;
    attempted = true;
    const token = generation;
    try {
      if (await send() === false && generation === token) requested = true;
    } catch {
      if (generation === token) requested = true;
    } finally {
      // Start the quiet interval after completion: a slow request queue or
      // signer cannot release two previously queued announces as one burst.
      const jitter = Math.floor(Math.max(0, Math.min(1, random())) * VISITOR_ANNOUNCE_JITTER_MS);
      due = now() + VISITOR_ANNOUNCE_MIN_MS + jitter;
      running = false;
      schedule();
    }
  }
  function cancel() {
    generation++;
    requested = false;
    clear();
  }
  return {
    request() { if (!stopped) { requested = true; schedule(); } },
    cancel,
    stop() { stopped = true; cancel(); },
  };
}
