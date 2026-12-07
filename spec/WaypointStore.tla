----------------------------- MODULE WaypointStore ------------------------------
(***************************************************************************)
(* Storage and sync, including crashes, damaged lines and cloned installs. *)
(*                                                                         *)
(* Every install appends lines to its own log file.  A line carries a      *)
(* stamp (l, c, id) and sets a field (a "key") to a value.  An install's   *)
(* database is a cache: for each key, the greatest line it has read,       *)
(* comparing by stamp and then by content.  Nothing else matters: not the  *)
(* order lines are read in, not which file they came from, not whether a   *)
(* line is read twice.                                                     *)
(*                                                                         *)
(* What the model allows, because the real world does:                     *)
(*   - lines are read in any order and any subset (sync may deliver any    *)
(*     part of any file, and conflict copies);                             *)
(*   - an install can crash after appending a line and before applying it; *)
(*   - a line can be torn or damaged (Torn): readers skip it;              *)
(*   - two devices can carry the same install id (a cloned phone), and so  *)
(*     can issue the same stamp with different content.                    *)
(*                                                                         *)
(* The two ordering rules an install must keep (Careful = TRUE):           *)
(*   R1  it does not make a new edit until it has applied all of its own   *)
(*       log (so: read your own file first at startup);                    *)
(*   R2  it does not read foreign lines between appending an edit and      *)
(*       applying it.                                                      *)
(* Careful = FALSE drops both, to show what they are for.                  *)
(* Clock = "hlc" is the design; "wall" stamps with the bare device clock.  *)
(***************************************************************************)
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS Devices,   \* numbers
          IdOf,      \* IdOf[d]: the install id device d carries
          Keys, Vals, MaxOps, MaxWall, Careful, Clock

VARIABLES log,   \* log[d]  : the lines device d has appended (a record, or TornLine)
          read,  \* read[d] : the lines d has applied, as <<device, index>> pairs
          db,    \* db[d][k]: d's cache, the winning line per key
          wall   \* wall[d] : d's own clock; devices need not agree

vars == <<log, read, db, wall>>

Max(a, b) == IF a > b THEN a ELSE b
NoOp(k) == [k |-> k, v |-> 0, l |-> 0, c |-> 0, id |-> 0]

LessLC(a, b) == a.l < b.l \/ (a.l = b.l /\ a.c < b.c)
\* Total order on lines for one key: stamp first, then content.
Less(a, b) == \/ LessLC(a, b)
              \/ (a.l = b.l /\ a.c = b.c /\ a.id < b.id)
              \/ (a.l = b.l /\ a.c = b.c /\ a.id = b.id /\ a.v < b.v)

Apply(cache, op) == IF Less(cache[op.k], op)
                    THEN [cache EXCEPT ![op.k] = op] ELSE cache

TornLine == [torn |-> TRUE]
Good(d, i) == log[d][i] # TornLine
Lines == {p \in Devices \X (1..MaxOps) : p[2] <= Len(log[p[1]])}
OwnDone(d) == \A i \in 1..Len(log[d]) : <<d, i>> \in read[d]

\* The greatest (l, c) in d's cache.  Rule: the clock state is derived
\* from the cache, never stored separately.
MaxLC(d) == LET m == CHOOSE k \in Keys : \A j \in Keys : ~LessLC(db[d][k], db[d][j])
            IN  [l |-> db[d][m].l, c |-> db[d][m].c]

Init == /\ log  = [d \in Devices |-> <<>>]
        /\ read = [d \in Devices |-> {}]
        /\ db   = [d \in Devices |-> [k \in Keys |-> NoOp(k)]]
        /\ wall = [d \in Devices |-> 0]

Tick(d) == /\ wall[d] < MaxWall
           /\ wall' = [wall EXCEPT ![d] = @ + 1]
           /\ UNCHANGED <<log, read, db>>

Stamp(d) == IF Clock = "hlc"
            THEN LET m  == MaxLC(d)
                     l2 == Max(m.l, wall[d])
                 IN  [l |-> l2, c |-> IF l2 = m.l THEN m.c + 1 ELSE 0]
            ELSE [l |-> wall[d], c |-> 0]

\* Step 1 of an edit: append the line and flush.  The cache is not touched.
Edit(d, k, v) ==
    /\ Len(log[d]) < MaxOps
    /\ Careful => OwnDone(d)                                   \* R1
    /\ LET s == Stamp(d)
       IN  log' = [log EXCEPT ![d] =
                     Append(@, [k |-> k, v |-> v, l |-> s.l, c |-> s.c, id |-> IdOf[d]])]
    /\ UNCHANGED <<read, db, wall>>

\* A crash in the middle of an append leaves a torn line.
Torn(d) == /\ Len(log[d]) < MaxOps
           /\ log' = [log EXCEPT ![d] = Append(@, TornLine)]
           /\ UNCHANGED <<read, db, wall>>

\* Apply one line: step 2 of an edit, catch-up after a crash, or sync.
\* A line may be applied again (1.7: a log processed again from its first
\* byte), also an own line that has lost to a later one since.
Take(d, e, i) ==
    /\ <<e, i>> \in Lines
    /\ (Careful /\ e # d) => OwnDone(d)                        \* R2
    /\ read' = [read EXCEPT ![d] = @ \cup {<<e, i>>}]
    /\ db'   = IF Good(e, i) THEN [db EXCEPT ![d] = Apply(@, log[e][i])] ELSE db
    /\ UNCHANGED <<log, wall>>

Next == \E d \in Devices :
           \/ Tick(d) \/ Torn(d)
           \/ \E k \in Keys, v \in Vals : Edit(d, k, v)
           \/ \E e \in Devices, i \in 1..MaxOps : Take(d, e, i)

Spec == /\ Init /\ [][Next]_vars
        /\ \A d, e \in Devices, i \in 1..MaxOps : WF_vars(Take(d, e, i))

-----------------------------------------------------------------------------
Known(d) == {log[p[1]][p[2]] : p \in {q \in read[d] : Good(q[1], q[2])}}

\* What a from-scratch rebuild from the lines d has read would produce.
Fold(d) == [k \in Keys |->
              LET S == {op \in Known(d) : op.k = k}
              IN  IF S = {} THEN NoOp(k)
                  ELSE CHOOSE op \in S : \A o \in S : o = op \/ Less(o, op)]

\* S1  The cache equals a rebuild from the lines read, whatever the order,
\*     whatever was torn, whoever shares an id.  So the cache can be
\*     deleted at any time, and installs that have read the same lines
\*     show the same thing.
CacheIsFold == \A d \in Devices : db[d] = Fold(d)

\* S2  The clock state derived from the cache covers every line read.
ClockCovers == \A d \in Devices : \A op \in Known(d) : ~LessLC(MaxLC(d), op)

\* S3  An edit, once applied by the install that made it, is what that
\*     install shows, even if another device's clock is ahead, and even if
\*     the install crashed between writing the line and applying it.
WriteWins == [][\A d \in Devices, i \in 1..MaxOps :
                  (i <= Len(log[d]) /\ <<d, i>> \notin read[d] /\ Take(d, d, i)) =>
                     (Good(d, i) => db'[d][log[d][i].k] = log[d][i])]_vars

\* 1.12 step 3.  One stamp for the whole edit, taken from the whole
\* cache: the new line's (l, c) is above the (l, c) of every entry in the
\* writer's cache, not only of the field it writes.
StampFresh == [][\A d \in Devices :
    (Len(log'[d]) = Len(log[d]) + 1 /\ log'[d][Len(log'[d])] # TornLine)
       => \A k \in Keys : LessLC(db[d][k], log'[d][Len(log'[d])])]_vars

\* S4  Once edits stop and sync keeps running, all installs agree for good.
Converges == <>[](\A d, e \in Devices : db[d] = db[e])

\* Model values: two installs with their own ids, or two devices sharing one id.
MCIdPlain  == <<1, 2>>
MCIdTwins  == <<1, 1>>
=============================================================================
