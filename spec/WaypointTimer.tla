----------------------------- MODULE WaypointTimer ------------------------------
(***************************************************************************)
(* Measured time.                                                          *)
(*                                                                         *)
(* A focus timer belongs to the install it was started on.  Each install   *)
(* publishes one synced value, its "run": either (task, start) or off.     *)
(* When a timer ends, the install writes one finished segment              *)
(* (task, install, start, end), both times read from its own clock, and    *)
(* sets its run to off.                                                    *)
(*                                                                         *)
(* A timer ends in one of six ways:                                        *)
(*   Stop      the user stops it                                           *)
(*   Switch    the user starts a timer on another task on this install     *)
(*   Complete  the user ticks the task done on this install                *)
(*   Correct   "Did you forget this timer?": the user enters the real time *)
(*   Learn     sync shows the task is now done (ticked on another install) *)
(*   See       sync shows another install's run is on and has a greater    *)
(*             stamp than this one (one timer per account)                 *)
(* In the last two the timer is ended at the other event's time, clamped   *)
(* into [its own start, its own now].                                      *)
(*                                                                         *)
(* A new timer never starts before the end of this install's latest        *)
(* segment, so its segments cannot overlap even if the clock is set back.  *)
(* Jumps = TRUE lets device clocks jump at any moment, to check exactly    *)
(* that; the guarantees about amounts of time are checked with FALSE.      *)
(*                                                                         *)
(* Done is an ordinary last-writer-wins field: a task can be un-ticked.    *)
(* The numbers n order all synced values (they stand for the stamps).      *)
(***************************************************************************)
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS Devices, Tasks, MaxT, MaxStarts, MaxDone,
          Skew,     \* Skew[d]: how far d's clock is off at the beginning
          Jumps     \* TRUE: clocks may jump

VARIABLES now,    \* true time
          run,    \* run[d]   : d's own timer [t, s, n], or None
          hist,   \* hist[d]  : every value d has published for its run
          seenI,  \* seenI[d][e] : how far into hist[e] device d has read
          segs,   \* finished segments, from all devices
          ends,   \* every timer end, also those that wrote no segment (checking only)
          dones,  \* published values of "done": [t, v, at, n, by]
          knows,  \* knows[d] : the done-values d has read
          ck,     \* ck[d]    : the greatest n d has seen or used
          truth,  \* truth[d][t] : time d's timer really ran on t      (checking only)
          lost,   \* lost[d][t]  : time taken off by Learn/See/Correct (checking only)
          real,   \* real[t]     : time during which some timer ran on t (checking only)
          plain,  \* plain[d][t] : d's timers on t only ever ended by Stop or Tick (checking only)
          skew    \* skew[d]     : how far d's clock is off now

vars == <<now, run, hist, seenI, segs, ends, dones, knows, ck, truth, lost, real, plain, skew>>

None    == [none |-> TRUE]
Wall(d) == now + skew[d]
Min(a, b) == IF a < b THEN a ELSE b
Max(a, b) == IF a > b THEN a ELSE b
Timing(d, t) == IF run[d] = None THEN FALSE ELSE run[d].t = t

\* The winning done-value for t among a set of read values.
Winner(K, t) == LET S == {r \in K : r.t = t}
                IN  CHOOSE r \in S : \A o \in S :
                       o = r \/ o.n < r.n \/ (o.n = r.n /\ o.by < r.by)
DoneIn(K, t)  == IF {r \in K : r.t = t} = {} THEN FALSE ELSE Winner(K, t).v
DoneFor(d, t) == DoneIn(knows[d], t)

StartsOf(d) == Cardinality({i \in 1..Len(hist[d]) : hist[d][i].on})

Init == /\ now = 0
        /\ run   = [d \in Devices |-> None]
        /\ hist  = [d \in Devices |-> <<>>]
        /\ seenI = [d \in Devices |-> [e \in Devices |-> 0]]
        /\ segs  = {} /\ ends = {} /\ dones = {}
        /\ knows = [d \in Devices |-> {}]
        /\ ck    = [d \in Devices |-> 0]
        /\ truth = [d \in Devices |-> [t \in Tasks |-> 0]]
        /\ lost  = [d \in Devices |-> [t \in Tasks |-> 0]]
        /\ real  = [t \in Tasks |-> 0]
        /\ plain = [d \in Devices |-> [t \in Tasks |-> TRUE]]
        /\ skew  = Skew

\* The end of d's latest segment (0 if it has none).
RECURSIVE MaxEnd(_)
MaxEnd(S) == IF S = {} THEN 0
             ELSE LET x == CHOOSE y \in S : TRUE
                      m == MaxEnd(S \ {x})
                  IN  IF x.e > m THEN x.e ELSE m
LastEnd(d) == MaxEnd({x \in segs : x.d = d})

\* The device clock is changed (by the user, or by network time).
Jump(d, k) == /\ Jumps /\ k # skew[d]
              /\ skew' = [skew EXCEPT ![d] = k]
              /\ UNCHANGED <<now, run, hist, seenI, segs, ends, dones, knows, ck, truth, lost, real, plain>>

Tick == /\ now < MaxT /\ now' = now + 1
        /\ truth' = [d \in Devices |-> [t \in Tasks |->
                       IF Timing(d, t) THEN truth[d][t] + 1 ELSE truth[d][t]]]
        /\ real'  = [t \in Tasks |->
                       IF \E d \in Devices : Timing(d, t) THEN real[t] + 1 ELSE real[t]]
        /\ UNCHANGED <<run, hist, seenI, segs, ends, dones, knows, ck, lost, plain, skew>>

\* Device d's timer (it has one) ends.  x is the time asked for; the end
\* is x brought into [start, now on d's clock].  n is the stamp for the
\* "off" value.  A zero-length segment is not written.  For checking only,
\* the segment remembers why the timer ended ("stop", "correct", "done",
\* "newer"), the stamp of the run it belonged to, and for a correction the
\* end that was asked for.
EndAt(d, x) == Max(run[d].s, Min(x, Wall(d)))
EndCore(d, x, why) ==
    LET e == EndAt(d, x)
    IN  /\ segs' = IF e > run[d].s
                   THEN segs \cup {[t |-> run[d].t, d |-> d, s |-> run[d].s,
                                    e |-> e, why |-> why, n |-> run[d].n,
                                    ref |-> IF why = "correct" THEN x ELSE 0]}
                   ELSE segs
        /\ ends' = ends \cup {[t |-> run[d].t, d |-> d, s |-> run[d].s,
                                e |-> e, why |-> why, n |-> run[d].n,
                                x |-> x, cap |-> Wall(d)]}
        /\ lost' = [lost EXCEPT ![d][run[d].t] =
                       @ + (IF Wall(d) > e THEN Wall(d) - e ELSE 0)]
        /\ plain' = [plain EXCEPT ![d][run[d].t] = @ /\ why \in {"stop", "switch"}]
End(d, x, n, why) ==
    /\ EndCore(d, x, why)
    /\ run'  = [run  EXCEPT ![d] = None]
    /\ hist' = [hist EXCEPT ![d] = Append(@, [on |-> FALSE, n |-> n])]

\* The user starts a timer on another task while one runs here: one edit
\* that ends the old timer at now and publishes the new run (6.1).  The
\* run is written once: there is no "off" value in between.
Switch(d, t) ==
    /\ run[d] # None /\ ~Timing(d, t) /\ ~DoneFor(d, t)
    /\ StartsOf(d) < MaxStarts
    /\ EndCore(d, Wall(d), "switch")
    /\ LET n == ck[d] + 1
           e == EndAt(d, Wall(d))
           s == IF e > run[d].s THEN Max(Max(Wall(d), LastEnd(d)), e)
                                ELSE Max(Wall(d), LastEnd(d))
       IN  /\ run'  = [run  EXCEPT ![d] = [t |-> t, s |-> s, n |-> n]]
           /\ hist' = [hist EXCEPT ![d] =
                         Append(@, [on |-> TRUE, t |-> t, s |-> s, n |-> n])]
           /\ ck'   = [ck EXCEPT ![d] = n]
    /\ UNCHANGED <<now, seenI, dones, knows, truth, real, skew>>

Stop(d) == /\ run[d] # None
           /\ End(d, Wall(d), ck[d] + 1, "stop")
           /\ ck' = [ck EXCEPT ![d] = @ + 1]
           /\ UNCHANGED <<now, seenI, dones, knows, truth, real, skew>>

\* Start timing t.  Only on a task this device does not know to be done,
\* and only when no timer is running here (Stop comes first otherwise).
Start(d, t) ==
    /\ run[d] = None /\ ~DoneFor(d, t)
    /\ StartsOf(d) < MaxStarts
    /\ LET n == ck[d] + 1
           s == Max(Wall(d), LastEnd(d))
       IN  /\ run'  = [run  EXCEPT ![d] = [t |-> t, s |-> s, n |-> n]]
           /\ hist' = [hist EXCEPT ![d] =
                         Append(@, [on |-> TRUE, t |-> t, s |-> s, n |-> n])]
           /\ ck'   = [ck EXCEPT ![d] = n]
    /\ UNCHANGED <<now, seenI, segs, ends, dones, knows, truth, lost, real, plain, skew>>

\* "Did you forget this timer?"  The user enters the time really spent,
\* anything from nothing up to what the timer shows.
Correct(d, m) == /\ run[d] # None
                 /\ run[d].s + m <= Wall(d)
                 /\ End(d, run[d].s + m, ck[d] + 1, "correct")
                 /\ ck' = [ck EXCEPT ![d] = @ + 1]
                 /\ UNCHANGED <<now, seenI, dones, knows, truth, real, skew>>

\* Tick (v = TRUE) or un-tick (v = FALSE) a task on this device.
SetDone(d, t, v) ==
    /\ DoneFor(d, t) # v
    /\ Cardinality(dones) < MaxDone
    /\ LET r == [t |-> t, v |-> v, at |-> Wall(d), w |-> Wall(d), n |-> ck[d] + 1, by |-> d]
       IN  /\ dones' = dones \cup {r}
           /\ knows' = [knows EXCEPT ![d] = @ \cup {r}]
    /\ IF v /\ Timing(d, t)
       THEN End(d, Wall(d), ck[d] + 2, "stop") /\ ck' = [ck EXCEPT ![d] = @ + 2]
       ELSE UNCHANGED <<run, hist, segs, ends, lost, plain>> /\ ck' = [ck EXCEPT ![d] = @ + 1]
    /\ UNCHANGED <<now, seenI, truth, real, skew>>

\* Sync delivers a done-value written on another device.
Learn(d, r) ==
    /\ r \in dones \ knows[d]
    /\ knows' = [knows EXCEPT ![d] = @ \cup {r}]
    /\ LET c == Max(ck[d], r.n)
       IN  IF Timing(d, r.t) /\ DoneIn(knows[d] \cup {r}, r.t)
           THEN /\ End(d, r.at, c + 1, "done")
                /\ ck' = [ck EXCEPT ![d] = c + 1]
           ELSE /\ UNCHANGED <<run, hist, segs, ends, lost, plain>>
                /\ ck' = [ck EXCEPT ![d] = c]
    /\ UNCHANGED <<now, seenI, dones, truth, real, skew>>

\* Sync delivers a later value of e's run (possibly skipping some).
See(d, e, i) ==
    /\ d # e /\ i > seenI[d][e] /\ i <= Len(hist[e])
    /\ seenI' = [seenI EXCEPT ![d][e] = i]
    /\ LET v == hist[e][i]
           c == Max(ck[d], v.n)
           newer == IF run[d] = None \/ ~v.on THEN FALSE
                    ELSE v.n > run[d].n \/ (v.n = run[d].n /\ e > d)
       IN  IF newer
           THEN /\ End(d, v.s, c + 1, "newer")
                /\ ck' = [ck EXCEPT ![d] = c + 1]
           ELSE /\ UNCHANGED <<run, hist, segs, ends, lost, plain>>
                /\ ck' = [ck EXCEPT ![d] = c]
    /\ UNCHANGED <<now, dones, knows, truth, real, skew>>

Next == \/ Tick
        \/ \E d \in Devices :
              \/ Stop(d) \/ \E k \in 0..2 : Jump(d, k)
              \/ \E t \in Tasks : Start(d, t) \/ Switch(d, t) \/ \E v \in BOOLEAN : SetDone(d, t, v)
              \/ \E m \in 0..(MaxT + 2) : Correct(d, m)
              \/ \E r \in dones : Learn(d, r)
              \/ \E e \in Devices, i \in 1..(2 * MaxStarts) : See(d, e, i)

Spec == Init /\ [][Next]_vars

-----------------------------------------------------------------------------
RECURSIVE Total(_)
Total(S) == IF S = {} THEN 0
            ELSE LET x == CHOOSE y \in S : TRUE IN (x.e - x.s) + Total(S \ {x})

Rec(d, t) == Total({x \in segs : x.d = d /\ x.t = t})

\* Measured time of a task as the product shows it: the length of the
\* union of its segments from all installs.
Measured(t) == Cardinality({u \in 0..(MaxT + 4) :
                  \E x \in segs : x.t = t /\ x.s <= u /\ u < x.e})

\* T1  No device times a task it knows to be done.
RunningNotDone == \A d \in Devices : run[d] # None => ~DoneFor(d, run[d].t)

\* T2  Every segment has positive length.
SegsPositive == \A x \in segs : x.s < x.e

\* T2b (clocks do not jump)  Every segment lies in its device's past.
SegsInPast == \A x \in segs : x.e <= Wall(x.d)

\* T2b, second half.  Every timer end, also one that wrote no segment,
\* is exactly where the 6.2 table says: the wanted end x brought into
\* [start, now], with
\*     - stop, switch: x is now;
\*     - correction: x is the corrected time, between start and now;
\*     - task ticked on another device: x is the time of that tick;
\*     - newer timer: x is the start of a run of another device that has a
\*       greater stamp.
EndsAsRuled == \A x \in ends :
    /\ x.e = Max(x.s, Min(x.x, x.cap))
    /\ x.why \in {"stop", "switch"} => x.x = x.cap
    /\ x.why = "correct" => (x.s <= x.x /\ x.x <= x.cap)
    /\ x.why = "done" =>
          \E r \in dones : r.t = x.t /\ r.v /\ r.by # x.d /\ x.x = r.at
    /\ x.why = "newer" =>
          \E e \in Devices \ {x.d} : \E i \in 1..Len(hist[e]) :
             /\ hist[e][i].on /\ x.x = hist[e][i].s
             /\ (hist[e][i].n > x.n \/ (hist[e][i].n = x.n /\ e > x.d))

\* A tick or un-tick carries the time on the clock of the device that made it.
DoneTimes == \A r \in dones : r.at = r.w

\* T1, second half.  A tick that arrives through sync ends the timer only if, with it,
\*     the task counts as done (a tick already overruled by a later
\*     un-tick does not end it).
LearnEndsOnlyIfDone == [][\A d \in Devices :
    (run[d] # None /\ run'[d] = None /\ knows'[d] # knows[d] /\ dones' = dones)
       => DoneIn(knows'[d], run[d].t)]_vars

\* T2b, rule 1 of 6.3.  A timer ended by a tick from another device ends
\*     at the time of the winning done-value this device then holds, not
\*     at the time of some other tick.
LearnEndsAtWinner == [][\A d \in Devices :
    (run[d] # None /\ run'[d] = None /\ knows'[d] # knows[d] /\ dones' = dones)
       => \E x \in ends' \ ends : x.x = Winner(knows'[d], run[d].t).at]_vars

\* T2b, correction.  A corrected timer ends exactly at its start plus the
\*     minutes the user entered.
CorrectEndsAtM == [][\A d \in Devices, m \in 0..(MaxT + 2) :
    Correct(d, m) => \E x \in ends' \ ends :
                        x.d = d /\ x.x = run[d].s + m /\ x.e = run[d].s + m]_vars

\* 6.2  A local tick or un-tick ends this device's timer only when it is a
\*      tick, made here, of the very task being timed; and never another
\*      device's timer.
TickEndsOnlyOwn == [][\A d \in Devices :
    (run[d] # None /\ run'[d] = None /\ dones' # dones)
       => \E r \in dones' \ dones : r.by = d /\ r.v /\ r.t = run[d].t]_vars

\* T3  One device never has two stretches of measured time that overlap,
\*     even if its clock jumps.
NoOverlap ==
    /\ \A a, b \in segs : (a # b /\ a.d = b.d) => (a.e <= b.s \/ b.e <= a.s)
    /\ \A d \in Devices : run[d] # None =>
          \A a \in segs : a.d = d => a.e <= run[d].s

\* T4  (clocks do not jump)  What a device has recorded for a task, plus what was taken off by
\*     a correction or by an event on another device, is exactly the time
\*     its timer ran on that task.  So nothing is ever invented, whatever
\*     the other device's clock says, and nothing is lost in local use.
Exact == \A d \in Devices, t \in Tasks :
            ~Timing(d, t) => Rec(d, t) + lost[d][t] = truth[d][t]

\* T4b (clocks do not jump)  In purely local use, with timers only ever
\*     ended by Stop or by ticking the task here, the recorded time is
\*     exactly the time the timer ran.
PlainExact == \A d \in Devices, t \in Tasks :
                 (plain[d][t] /\ ~Timing(d, t)) => Rec(d, t) = truth[d][t]

\* T5  The published run always matches the real one.
RunPublished == \A d \in Devices :
    IF run[d] = None
    THEN hist[d] = <<>> \/ ~hist[d][Len(hist[d])].on
    ELSE /\ hist[d] # <<>>
         /\ hist[d][Len(hist[d])] =
               [on |-> TRUE, t |-> run[d].t, s |-> run[d].s, n |-> run[d].n]

\* T6  One timer per account: once every device has read every other
\*     device's latest run, at most one timer is running.
OneTimer == (\A d, e \in Devices : d # e => seenI[d][e] = Len(hist[e])) =>
               Cardinality({d \in Devices : run[d] # None}) <= 1

\* T7  With clocks that agree, the measured time of a task is never more
\*     than the time during which a timer really ran on it, even when two
\*     devices timed it at once.  (Checked only in the zero-skew model.)
NoDoubleCount == \A t \in Tasks : Measured(t) <= real[t]

\* State constraint of the _jumpsR config only: the second install publishes
\* one run value, the first at most three.
BoundR == Len(hist[2]) <= 1 /\ Len(hist[1]) <= 3
\* State constraint of the _jumpsD config only: the second install publishes
\* no run value (it only ticks), the first at most three.
BoundD == Len(hist[2]) = 0 /\ Len(hist[1]) <= 3

MCSkewA == <<0, 2>>
MCSkewB == <<2, 0>>
MCSkew0 == <<0, 0>>
MCSkew1 == <<1>>
MCSkew3 == <<0, 1, 2>>
=============================================================================
