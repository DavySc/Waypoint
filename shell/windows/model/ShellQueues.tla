---------------------------- MODULE ShellQueues ----------------------------
(* The two queues between the Windows shell's UI thread and its core thread
   (STYLE.md CONV-12, ARCH-3 item 6; src/bridge.c, src/core_thread.c,
   src/main.c).

   The UI posts actions numbered 1, 2, ...  The core thread takes them in
   order, applies each, and when the queue is empty puts one screen that
   carries the number of the last action applied; then, outside the lock,
   it wakes the UI with a message.  A screen not yet taken is replaced.
   The UI takes the screen when a wake message arrives.

   Checked: every action is applied exactly once and in order (Applied);
   the UI never draws an older screen after a newer one (Newer); a screen
   waiting in the slot always has a wake on its way (Woken); and once the
   UI stops posting, it ends up drawing the screen of its last action
   (Settles). *)
EXTENDS Integers, Sequences

CONSTANT N            \* actions the UI posts
CONSTANT PLANT        \* "none"; or a planted bug that a property must catch (TEST-5):
                      \* "lifo" takes the newest action first, "wake_first"
                      \* wakes the UI before the screen is in the slot

VARIABLES
    posted,   \* number of the last action posted
    queue,    \* actions waiting, oldest first
    applied,  \* actions the core applied, in the order applied
    last,     \* number of the last action applied (0: none yet)
    dirty,    \* the core applied something since its last screen
    pc,       \* core thread: "run", or "wake" between putting and waking
    slot,     \* the screen waiting for the UI: an action number, or -1
    wakes,    \* wake messages in the UI's message queue
    drawn     \* the screen the UI draws: an action number, or -1

vars == <<posted, queue, applied, last, dirty, pc, slot, wakes, drawn>>

Init ==
    /\ posted = 0 /\ queue = <<>> /\ applied = <<>> /\ last = 0
    /\ dirty = TRUE      \* the first screen comes without an action
    /\ pc = "run" /\ slot = -1 /\ wakes = 0 /\ drawn = -1

UiPost ==
    /\ posted < N
    /\ posted' = posted + 1
    /\ queue' = Append(queue, posted + 1)
    /\ UNCHANGED <<applied, last, dirty, pc, slot, wakes, drawn>>

CoreTake ==
    /\ pc = "run" /\ queue # <<>>
    /\ LET next == IF PLANT = "lifo" THEN queue[Len(queue)] ELSE Head(queue)
       IN /\ applied' = Append(applied, next)
          /\ last' = next
    /\ queue' = IF PLANT = "lifo" THEN SubSeq(queue, 1, Len(queue) - 1) ELSE Tail(queue)
    /\ dirty' = TRUE
    /\ UNCHANGED <<posted, pc, slot, wakes, drawn>>

\* wpw_bridge_put_screen: under the lock, replace the slot ...
CorePut ==
    /\ pc = "run" /\ dirty /\ queue = <<>>
    /\ dirty' = FALSE
    /\ pc' = "wake"
    /\ IF PLANT = "wake_first"
       THEN wakes' = wakes + 1 /\ UNCHANGED slot
       ELSE slot' = last /\ UNCHANGED wakes
    /\ UNCHANGED <<posted, queue, applied, last, drawn>>

\* ... then, after the lock, post the wake message.
CoreWake ==
    /\ pc = "wake"
    /\ pc' = "run"
    /\ IF PLANT = "wake_first"
       THEN slot' = last /\ UNCHANGED wakes
       ELSE wakes' = wakes + 1 /\ UNCHANGED slot
    /\ UNCHANGED <<posted, queue, applied, last, dirty, drawn>>

\* WM_APP_SCREEN: take the slot, if anything is in it.
UiTake ==
    /\ wakes > 0
    /\ wakes' = wakes - 1
    /\ IF slot # -1 THEN drawn' = slot /\ slot' = -1 ELSE UNCHANGED <<drawn, slot>>
    /\ UNCHANGED <<posted, queue, applied, last, dirty, pc>>

Next == UiPost \/ CoreTake \/ CorePut \/ CoreWake \/ UiTake

Spec == Init /\ [][Next]_vars /\ WF_vars(CoreTake) /\ WF_vars(CorePut)
                              /\ WF_vars(CoreWake) /\ WF_vars(UiTake)

TypeOK ==
    /\ posted \in 0..N /\ last \in 0..N /\ slot \in -1..N /\ drawn \in -1..N
    /\ pc \in {"run", "wake"} /\ wakes \in Nat

Applied == applied = [i \in 1..Len(applied) |-> i]
Woken == slot # -1 => (wakes > 0 \/ pc = "wake")
Newer == [][drawn' >= drawn]_vars
Settles == <>[](posted = N => drawn = N)
\* The state space is finite only with the wakes bounded.
Bound == wakes <= N + 2
=============================================================================
