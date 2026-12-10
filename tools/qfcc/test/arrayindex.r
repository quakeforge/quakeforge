#include "test-harness.h"

int a = 42;
int b = 69;
int arr[] = { 3, 5, 8, 13 };
int ind;

int
main ()
{
	int ret = 0;
	ind = 3;
	int x = arr[ind - 1];
	if (x != arr[2]) {
		printf ("x(%d) != arr[2](%d)\n", x, arr[2]);
		ret = 1;
	}
	ind = 1;
	int y = arr[ind + 1];
	if (y != arr[2]) {
		printf ("y(%d) != arr[2](%d)\n", y, arr[2]);
		ret = 1;
	}
	return ret;
}
