# Обгортка для make; сама збірка описана в tools/build.py
PY ?= python
.PHONY: all lab3 lab4 lab5 clean
all: ; $(PY) ../tools/build.py lab3 lab4 lab5
lab3 lab4 lab5: ; $(PY) ../tools/build.py $@
clean: ; rm -rf build
