# probes: separate test apps

`ethanol/` is a read-only app that checks whether the head unit can read a live ethanol value from the engine computer. It is not part of MEthanol.

## What to read

| Job | Read |
| --- | --- |
| What it does and why | ethanol/README.md |
| Requests and answer parsing | ethanol/probe.hpp |
| Its program and package | ethanol/main.cpp, ethanol/package.args |
| Desktop checks | ethanol/tests/model.cpp |

## Skip unless the job is about it

- The whole folder for any change to MEthanol itself.

## Careful

- It only reads from the engine computer. Keep it that way.
