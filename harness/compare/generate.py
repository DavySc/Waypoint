"""Random sequences of steps (HARNESS.md layer 3), from two sources that
share one vocabulary (steps.py):

- `sequences()`, a Hypothesis strategy.  Hypothesis shrinks a failing
  sequence to a minimal one; this is what the comparison with the core
  runs on.
- `sequence(seed)` and `corpus(count)`, from Python's seeded generator.
  The n-th sequence of the corpus is the same on every machine and with
  every version of Hypothesis, so "found within the first N sequences" is
  a fact that can be checked again.  `shrink()` makes a failing sequence
  of the corpus small.
"""

import random

from harness.compare.steps import NUMBERS, TITLES, VOCABULARY

KINDS = tuple(kind for kind, (weight, _) in VOCABULARY.items() for _ in range(weight))
SHORTEST, LONGEST = 30, 80              # steps in a sequence of the corpus


def one_step(index, title, number, scope=None):
    """A random step.  `index(n)` draws an integer 0..n-1, `title()` and
    `number()` a text for a text field and for a number field.  A scope
    (scope.py) has a vocabulary of its own."""
    kinds, vocabulary = (KINDS, VOCABULARY) if scope is None else (scope.kinds, scope.vocabulary)
    kind = kinds[index(len(kinds))]
    step = [kind]
    for spec in vocabulary[kind][1]:
        if spec == "d":
            step.append(1 if index(4) == 3 else 0)   # mostly the first device
        elif spec == "t":
            step.append(title())
        elif spec == "u":
            step.append(number())
        else:
            step.append(index(spec))
    return tuple(step)


def sequence(seed, scope=None):
    """The sequence of this seed."""
    rng = random.Random(seed)

    def index(n):
        return rng.randrange(n)

    length = SHORTEST + index(LONGEST - SHORTEST + 1)
    return [one_step(index, lambda: TITLES[index(len(TITLES))],
                     lambda: NUMBERS[index(len(NUMBERS))], scope) for _ in range(length)]


def corpus(count, first=0, scope=None):
    """Sequences number `first` to `first + count - 1`."""
    return [sequence(seed, scope) for seed in range(first, first + count)]


def sequences(longest=40, scope=None):
    """The Hypothesis strategy: lists of steps."""
    from hypothesis import strategies as st

    titles = st.one_of(st.sampled_from(TITLES), st.text(max_size=12))
    numbers = st.one_of(st.sampled_from(NUMBERS), st.text("0123456789 a", max_size=6))

    @st.composite
    def steps(draw):
        return one_step(lambda n: draw(st.integers(0, n - 1)),
                        lambda: draw(titles), lambda: draw(numbers), scope)

    return st.lists(steps(), min_size=1, max_size=longest)


def well_formed(step, scope=None):
    """True when the step is one the vocabulary (of the scope) can make."""
    vocabulary = VOCABULARY if scope is None else scope.vocabulary
    if not step or step[0] not in vocabulary:
        return False
    specs = vocabulary[step[0]][1]
    if len(step) != 1 + len(specs):
        return False
    for value, spec in zip(step[1:], specs):
        if spec in ("t", "u"):
            if not isinstance(value, str):
                return False
        elif not isinstance(value, int) or not 0 <= value < (2 if spec == "d" else spec):
            return False
    return True


def shrink(steps, fails):
    """A smaller sequence that still fails.  `fails(steps)` says whether a
    sequence fails.  Steps are taken out, in blocks and then one by one,
    and then each argument is tried at its simplest value, until nothing
    more can go."""
    steps = list(steps)
    assert fails(steps)
    block = max(1, len(steps) // 2)
    while block >= 1:
        at = 0
        while at < len(steps):
            shorter = steps[:at] + steps[at + block:]
            if shorter and fails(shorter):
                steps = shorter
            else:
                at += block
        block //= 2
    changed = True
    while changed:
        changed = False
        for at, step in enumerate(steps):
            for arg in range(1, len(step)):
                simplest = ("x" if isinstance(step[arg], str) else 0)
                if step[arg] == simplest or step[arg] == "":
                    continue
                simpler = steps[:at] + [step[:arg] + (simplest,) + step[arg + 1:]] \
                    + steps[at + 1:]
                if fails(simpler):
                    steps, step, changed = simpler, simpler[at], True
        for at in range(len(steps) - 1, -1, -1):
            shorter = steps[:at] + steps[at + 1:]
            if shorter and fails(shorter):
                steps, changed = shorter, True
    return steps
