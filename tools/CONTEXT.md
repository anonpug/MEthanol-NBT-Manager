# tools: checks and scripts

## What to read

| Job | Read |
| --- | --- |
| Inputs check used by make | check_build.py |
| Check car programs built by CI before signing | check_cloud_build.py |
| Check the ARM program and its declaration | check_package.py |
| Check NBT Manager accepts the package | verify_package.sh |
| Redraw the menu icon | make_icon.py |
| Turn screen captures into PNG | ppm_to_png.py |

## Skip unless the job is about it

- All of it for app behavior: nothing here runs in the car.

## Careful

- verify_package.sh signs with a throwaway key only.
