.PHONY: all c ts demo python test clean

all: c ts

c:
	cmake -S c -B c/build -DCMAKE_BUILD_TYPE=Release
	cmake --build c/build -j4

ts:
	pnpm run build

demo: ts

python: c
	python3 -m unittest discover -s python -p "test_*.py" -v

test: c
	./c/build/test_kiolec
	pnpm test
	python3 -m unittest discover -s python -p "test_*.py" -v

clean:
	rm -rf c/build dist
