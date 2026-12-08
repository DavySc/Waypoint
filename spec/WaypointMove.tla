------------------------------ MODULE WaypointMove ------------------------------
(***************************************************************************)
(* Does the day fit, and the "move one of these" panel.  One device.       *)
(*                                                                         *)
(* A day has a budget of minutes (it differs per weekday).  A day is       *)
(* "over" when the planned minutes of everything on it exceed the budget.  *)
(* On an over day the panel offers to move a task to the next day.         *)
(*                                                                         *)
(* Guarded = TRUE is the design: the primary (blue) Move button is shown   *)
(* only when the move leaves BOTH days fitting.  Guarded = FALSE is the    *)
(* earlier rule (only the source day is looked at), kept to show it fails. *)
(***************************************************************************)
EXTENDS Integers, Sequences, FiniteSets

CONSTANTS Tasks, MaxDay, MaxMin, Budget, Guarded   \* Budget[d + 1] for day d

Days  == 0..MaxDay
NoDay == MaxDay + 1          \* on the To-do list, not on a day

VARIABLE task   \* task[t] = [day, fixed, done, min]; min = 0 means "no length"

\* Planned minutes on day d, given a task table tk.
RECURSIVE LoadOf(_, _, _)
LoadOf(tk, S, d) == IF S = {} THEN 0
                    ELSE LET t == CHOOSE x \in S : TRUE
                         IN  (IF tk[t].day = d THEN tk[t].min ELSE 0)
                             + LoadOf(tk, S \ {t}, d)

FreeIn(tk, d) == Budget[d + 1] - LoadOf(tk, Tasks, d)   \* negative = "over"
Free(d) == FreeIn(task, d)
Over(d) == Free(d) < 0

\* What the panel may offer.  (The task being timed is also left out; that
\* condition is not modelled here.)
Movable(t) == /\ task[t].day \in Days /\ task[t].day < MaxDay
              /\ Over(task[t].day)
              /\ ~task[t].done /\ ~task[t].fixed /\ task[t].min > 0

\* The primary button.
Blue(t) == /\ Free(task[t].day) + task[t].min >= 0
           /\ Guarded => Free(task[t].day + 1) - task[t].min >= 0

Init == task = [t \in Tasks |-> [day |-> NoDay, fixed |-> FALSE,
                                 done |-> FALSE, min |-> 0]]

\* Put a task on a day (with or without a start time) or back on To-do.
Place(t, d, f) == /\ d \in Days \/ (d = NoDay /\ ~f)
                  /\ task' = [task EXCEPT ![t].day = d, ![t].fixed = f]
SetMin(t, m)   == task' = [task EXCEPT ![t].min = m]
Toggle(t)      == task' = [task EXCEPT ![t].done = ~@]

\* The panel's Move button.
Move(t) == /\ Movable(t)
           /\ task' = [task EXCEPT ![t].day = @ + 1]

Next == \E t \in Tasks :
           \/ \E d \in Days \cup {NoDay}, f \in BOOLEAN : Place(t, d, f)
           \/ \E m \in 0..MaxMin : SetMin(t, m)
           \/ Toggle(t) \/ Move(t)

Spec == Init /\ [][Next]_task

-----------------------------------------------------------------------------
\* M1  A start time only exists on a day.
FixedNeedsDay == \A t \in Tasks : task[t].fixed => task[t].day \in Days

\* M1b The day totals count every task on a day, done or not: over all
\*     days and the To-do list together, no planned minute is left out.
RECURSIVE SumMin(_)
SumMin(S) == IF S = {} THEN 0
             ELSE LET t == CHOOSE x \in S : TRUE IN task[t].min + SumMin(S \ {t})
RECURSIVE SumLoad(_)
SumLoad(D) == IF D = {} THEN 0
              ELSE LET d == CHOOSE x \in D : TRUE
                   IN  (Budget[d + 1] - Free(d)) + SumLoad(D \ {d})
LoadCountsAll == SumLoad(Days) + SumMin({t \in Tasks : task[t].day = NoDay})
                    = SumMin(Tasks)

\* M1c The button is blue exactly when making the move would leave both
\*     days fitting (computed here by actually making the move).
BlueExact == \A t \in Tasks : Movable(t) =>
    LET tk == [task EXCEPT ![t].day = @ + 1]
    IN  Blue(t) <=> (FreeIn(tk, task[t].day) >= 0 /\ FreeIn(tk, task[t].day + 1) >= 0)

\* M2, second half.  Every task that meets the conditions can be moved.
\* Written out again here, without using Movable, so that a Movable that
\* offers too little is caught.
OfferComplete == \A t \in Tasks :
    ( /\ task[t].day \in Days /\ task[t].day < MaxDay
      /\ Free(task[t].day) < 0
      /\ ~task[t].done /\ ~task[t].fixed /\ task[t].min > 0 ) => ENABLED <<Move(t)>>_task

\* The properties below are about steps taken with the Move button.
\* MoveOf(t) recognises such a step without using Movable or Blue.
MoveOf(t) == /\ task[t].day \in Days
             /\ task' = [task EXCEPT ![t].day = task[t].day + 1]

\* M2  The panel only ever moves a task that is on an over day, is not
\*     done, has no start time and has a length; and it lands on the very
\*     next day with nothing else about it changed.
OfferSound == [][\A t \in Tasks : Move(t) =>
                    /\ MoveOf(t)
                    /\ task[t].day + 1 \in Days
                    /\ Free(task[t].day) < 0
                    /\ ~task[t].done /\ ~task[t].fixed /\ task[t].min > 0]_task

\* M3  Every move the panel offers makes the over day less over.
MoveHelps == [][\A t \in Tasks :
                  Move(t) => FreeIn(task', task[t].day) > Free(task[t].day)]_task

\* M4  The blue button keeps its promise: afterwards neither the day the
\*     task left nor the day it landed on is over.
BlueIsSafe == [][\A t \in Tasks :
                   (Move(t) /\ Blue(t)) =>
                      /\ FreeIn(task', task[t].day) >= 0
                      /\ FreeIn(task', task[t].day + 1) >= 0]_task

\* Model value: day 0 has budget 2, day 1 has budget 3.
MCBudget == <<2, 3>>
MCBudget3 == <<1, 1, 2>>
MCBudget0 == <<1, 0, 1>>
=============================================================================
