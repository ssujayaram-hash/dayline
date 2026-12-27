# Dayline

**Dayline** is an automatic daily phone activity journal with an interactive terminal interface, written in zero-dependency **C++17**.

## Features

- **Automatic Journal Synthesis** — Turns raw phone activity sessions into a daily narrative covering screen time vs. goal, pickups, peak hour, longest phone-free focus gap, category balance, and late-night usage.
- **Auto-Categorization** — Automatically classifies apps into *Productivity*, *Communication*, *Social*, *Media*, *Health*, *Finance*, *Utilities*, or *Other*.
- **Interactive 5-Tab Interface** —
  1. **Overview**: Daily snapshot, Focus Score (0–100), auto-generated journal entry, category bar chart, and 24-hour activity rhythm.
  2. **Timeline**: Scrollable chronological sessions with category filters, search, add, and delete.
  3. **Insights**: Ranked top apps and 7-day screen time trend.
  4. **Journal**: Personal mood, daily highlight, reflection note, and editable screen-time goal.
  5. **Auto-Sync**: Live inbox watcher (`data/phone_inbox.csv`), one-shot sync, event simulator, and Markdown report export.
- **Automatic Inbox Sync** — Watches `data/phone_inbox.csv` (deduplicated) so you can append phone exports from Android (Tasker / UsageStats CSV) or iOS Shortcuts.
- **Markdown Export** — Exports a formatted daily journal report to `reports/dayline-YYYY-MM-DD.md`.
- **First-Run Seed Data** — Automatically generates 4 days of realistic sample activity on first run so you can explore right away.

## Build & Run

Using PowerShell:
```powershell
.\build.ps1
.\build\dayline.exe
```

Or using `cmd`:
```cmd
build.bat
build\dayline.exe
```

## CLI Options

```text
dayline [options]
  --date YYYY-MM-DD   Open a specific date (default: today)
  --watch             Start with Live Auto-Sync inbox watcher enabled
  --sync              Sync data/phone_inbox.csv and exit
  --summary           Print non-interactive daily summary and exit
  --export            Export Markdown report for active date and exit
  --simulate          Append one simulated phone event for active date
  --data-dir <path>   Custom data directory (default: data)
  --help              Show this help message
```

## Keyboard Controls

| Key | Action |
| --- | --- |
| `1`–`5` | Switch tabs (Overview, Timeline, Insights, Journal, Auto-Sync) |
| `[` / `]` or `←` / `→` | Previous / Next day |
| `t` | Jump to today |
| `w` | Toggle live inbox auto-watch |
| `s` | Sync `data/phone_inbox.csv` now |
| `r` | Simulate a live auto-captured phone event |
| `a` | Manually log a phone activity event |
| `e` | Export Markdown daily journal report |
| `j` / `k` or `↑` / `↓` | Navigate sessions (Timeline tab) |
| `f` | Cycle category filter (Timeline tab) |
| `/` | Search app/note (Timeline tab) |
| `d` | Delete selected session (Timeline tab) |
| `m` / `h` / `n` / `g` | Edit Mood / Highlight / Note / Goal (Journal tab) |
| `q` | Quit |

## Phone Inbox CSV Format

Append rows to `data/phone_inbox.csv` (automatically created on first run):

```csv
date,start_time,duration_min,app_name,category,pickup,note
2026-12-24,14:30,15,Notion,Productivity,1,Afternoon planning
```

`category`, `pickup`, and `note` are optional — Dayline auto-categorizes any app name if `category` is left blank.
# dayline

Benefits to end users.

1. Track screen time
Understand how much time you spend using your smartphone throughout the day.

2. View activity history
Review your phone activity and see how your usage changes throughout the day.

3. Understand app categories
See usage across categories such as Productivity, Social, Communication, Media and Reading.

4. Daily mood and reflection
Record your mood and write personal reflections about your day.

5. Discover daily insights
Understand your activity patterns, busiest periods and longest usage sessions.

6. Export and share your journal
Export your Dayline journal and share your daily activity summary.