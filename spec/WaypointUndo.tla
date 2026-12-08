------------------------------ MODULE WaypointUndo ------------------------------
(***************************************************************************)
(* Undo.  An undo slot belongs to one field of one task.  It remembers the *)
(* value before the user's change, and the stamp and value that change     *)
(* wrote.  Undo is on offer only while the field's winning entry still has *)
(* exactly that stamp and that value.  Anything that wins the field after  *)
(* it, here or on another device, takes the offer away: a later stamp      *)
(* (even with the same value), or the same stamp with another value        *)
(* (possible only when two devices share an install id).                   *)
(*                                                                         *)
(* The model has one device.  "Remote" is a record from another device     *)
(* winning the field.  ver[t][f] stands for the winning record's stamp.    *)
(***************************************************************************)
EXTENDS Naturals

CONSTANTS Tasks, Fields, Place, Vals, MaxVer
ASSUME Place \in Fields

None == [none |-> TRUE]

VARIABLES val,   \* val[t][f]  : the field's value
          ver,   \* ver[t][f]  : stamp of the winning record
          slot,  \* slot[t][f] : None, or [before, ver, after]
          last   \* last[t][f] : checking only.  None, or [before, after] of the
                 \* user's change, if nothing has written the field since.

vars == <<val, ver, slot, last>>

Offered(t, f) == IF slot[t][f] = None THEN FALSE
                 ELSE slot[t][f].ver = ver[t][f] /\ slot[t][f].after = val[t][f]

Init == /\ val  = [t \in Tasks |-> [f \in Fields |-> CHOOSE v \in Vals : TRUE]]
        /\ ver  = [t \in Tasks |-> [f \in Fields |-> 0]]
        /\ slot = [t \in Tasks |-> [f \in Fields |-> None]]
        /\ last = [t \in Tasks |-> [f \in Fields |-> None]]

\* For the place field the values stand for: 1 = a place on day A (or the
\* To-do list), 2 and 3 = two places on day B (same day, different part
\* or start time).  Creating a task is not modelled.
DayOf(v) == IF v = 1 THEN 1 ELSE 2

\* 7.1: a change fills the slot, except a place change that keeps the day.
Fills(f, old, v) == f # Place \/ DayOf(old) # DayOf(v)

\* The user changes a field on this device.  The slot is filled, or (7.1)
\* emptied when it is a place change within one day.
Local(t, f, v) ==
    /\ ver[t][f] < MaxVer /\ v # val[t][f]
    /\ val'  = [val  EXCEPT ![t][f] = v]
    /\ ver'  = [ver  EXCEPT ![t][f] = @ + 1]
    /\ slot' = [slot EXCEPT ![t][f] =
                   IF Fills(f, val[t][f], v)
                   THEN [before |-> val[t][f], ver |-> ver[t][f] + 1, after |-> v]
                   ELSE None]
    /\ last' = [last EXCEPT ![t][f] =
                   IF Fills(f, val[t][f], v)
                   THEN [before |-> val[t][f], after |-> v] ELSE None]

\* A record from another device wins the field.  It may carry any value,
\* including the one already there.  Nothing is done to the slot.
Remote(t, f, v) == /\ ver[t][f] < MaxVer
                   /\ val'  = [val EXCEPT ![t][f] = v]
                   /\ ver'  = [ver EXCEPT ![t][f] = @ + 1]
                   /\ last' = [last EXCEPT ![t][f] = None]
                   /\ UNCHANGED slot

\* A record with the SAME stamp but another value wins the field (two
\* devices sharing an install id issued the same stamp).  Values are
\* numbers here so that "greater value" has a meaning.
RemoteTie(t, f, v) == /\ v > val[t][f]      \* ties are broken towards the greater value
                      /\ val'  = [val EXCEPT ![t][f] = v]
                      /\ last' = [last EXCEPT ![t][f] = None]
                      /\ UNCHANGED <<ver, slot>>

Undo(t, f) == /\ Offered(t, f) /\ ver[t][f] < MaxVer
              /\ val'  = [val  EXCEPT ![t][f] = slot[t][f].before]
              /\ ver'  = [ver  EXCEPT ![t][f] = @ + 1]
              /\ slot' = [slot EXCEPT ![t][f] = None]
              /\ last' = [last EXCEPT ![t][f] = None]

\* The app is closed, or the date changes.
Expire == /\ slot' = [t \in Tasks |-> [f \in Fields |-> None]]
          /\ UNCHANGED <<val, ver, last>>

Next == \/ Expire
        \/ \E t \in Tasks, f \in Fields :
              \/ Undo(t, f)
              \/ \E v \in Vals : Local(t, f, v) \/ Remote(t, f, v) \/ RemoteTie(t, f, v)

Spec == Init /\ [][Next]_vars

-----------------------------------------------------------------------------
\* U1  Undo is on offer only for the user's own latest change of that
\*     field, and only while nothing has written the field since.
UndoFresh == \A t \in Tasks, f \in Fields :
                Offered(t, f) => /\ last[t][f] # None
                                 /\ val[t][f] = last[t][f].after
                                 /\ slot[t][f].before = last[t][f].before

\* U2  Undo puts back exactly the value from before that change, and
\*     touches no other field.
UndoRestores == [][\A t \in Tasks, f \in Fields :
                     Undo(t, f) =>
                        /\ val' = [val EXCEPT ![t][f] = last[t][f].before]
                        /\ ver' = [ver EXCEPT ![t][f] = @ + 1]
                        /\ slot' = [slot EXCEPT ![t][f] = None]
                        /\ ~Offered(t, f)']_vars

\* A check on the model, beside U2: an Undo on offer can be taken, and taking it changes
\* something.  Without this, UndoRestores would hold for an Undo that
\* never acts or does nothing.
UndoLive == \A t \in Tasks, f \in Fields :
               (Offered(t, f) /\ ver[t][f] < MaxVer) => ENABLED <<Undo(t, f)>>_vars

\* U3  Right after the user changes len, or moves a task to another day,
\*     Undo for it is on offer; after a place change within a day it is not.
\*     Written without Fills, so that a wrong Fills is caught.
OfferedAfterChange == [][\A t \in Tasks, f \in Fields, v \in Vals :
    Local(t, f, v) =>
       (Offered(t, f)' <=> (f # Place \/ (val[t][f] = 1) # (v = 1)))]_vars

\* U4  After the app closes or the date changes, no Undo is on offer.
ExpireClears == [][Expire => \A t \in Tasks, f \in Fields : ~Offered(t, f)']_vars
\* A check on the model: while a slot is filled, Expire can be taken and
\* changes something, so ExpireClears cannot pass by Expire doing nothing.
ExpireLive == (\E t \in Tasks, f \in Fields : slot[t][f] # None)
                 => ENABLED <<Expire>>_vars
=============================================================================
