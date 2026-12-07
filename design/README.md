# Waypoint design

The design canvas for Waypoint: every screen for the phone and for Windows, and the two flows, as images and as the source they were drawn from.

- `images/` holds one picture per board.
- `canvas/` holds the source of each board (`*.dc.html`) and their layout (`canvas.json`). They are files of a Claude design canvas and do not open on their own in a browser.
- `icon-concepts.html` is the page the app icon was chosen from; the chosen icon is in `assets/icon/`.

The rule book `spec/SPEC.md` decides what the app does and every text it shows. Where a picture here differs from it (for example the day name, which the rule book writes with the year), the rule book wins. The pictures decide layout, colours, type and spacing.

## Screens

### Phone: Today

![Phone: Today](images/Main.png)

Source: `canvas/Main.dc.html`

### Phone: To-do

![Phone: To-do](images/Todo.png)

Source: `canvas/Todo.dc.html`

### Phone: Focus

![Phone: Focus](images/Focus.png)

Source: `canvas/Focus.dc.html`

### Phone: Today, dark

![Phone: Today, dark](images/TodayDark.png)

Source: `canvas/TodayDark.dc.html`

### Windows: 3 days

![Windows: 3 days](images/Desktop.png)

Source: `canvas/Desktop.dc.html`

### Windows: 3 days, dark

![Windows: 3 days, dark](images/W3Dark.png)

Source: `canvas/W3Dark.dc.html`

### Windows: Agenda

![Windows: Agenda](images/AgendaLight.png)

Source: `canvas/AgendaLight.dc.html`

### Windows: Agenda, dark

![Windows: Agenda, dark](images/AgendaDark.png)

Source: `canvas/AgendaDark.dc.html`

### Windows: Day

![Windows: Day](images/DayLight.png)

Source: `canvas/DayLight.dc.html`

## Flow: taking the measured number

### 1. Tap the amber note

![1. Tap the amber note](images/Flow1.png)

Source: `canvas/Flow1.dc.html`

### 2. See the evidence and choose

![2. See the evidence and choose](images/Flow2.png)

Source: `canvas/Flow2.dc.html`

### 3. Card and day update

![3. Card and day update](images/Flow3.png)

Source: `canvas/Flow3.dc.html`

### Windows: the same step 2

![Windows: the same step 2](images/FlowWin.png)

Source: `canvas/FlowWin.dc.html`

## Flow: moving a task to another day

### 1. Tap the amber day total

![1. Tap the amber day total](images/Move1.png)

Source: `canvas/Move1.dc.html`

### 2. Pick a task to move

![2. Pick a task to move](images/Move2.png)

Source: `canvas/Move2.dc.html`

### 3. The day fits

![3. The day fits](images/Move3.png)

Source: `canvas/Move3.dc.html`

### Windows: step 2

![Windows: step 2](images/MoveWin.png)

Source: `canvas/MoveWin.dc.html`

### Windows: step 3

![Windows: step 3](images/MoveWin3.png)

Source: `canvas/MoveWin3.dc.html`

### When the next day is too full: no blue button

![When the next day is too full: no blue button](images/Move4.png)

Source: `canvas/Move4.dc.html`

### Windows: next day too full

![Windows: next day too full](images/MoveWin4.png)

Source: `canvas/MoveWin4.dc.html`
