int main() {
    int i, sum;
    i = 0;
    sum = 0;
    for (i = 0; i < 6; i = i + 1) {
        if (i != 3 && i < 5) {
            sum = sum + i;
        }
    }
    printf(sum);
    return 0;
}
