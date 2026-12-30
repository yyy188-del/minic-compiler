int main() {
    int i, total;
    total = 0;
    for (i = 0; i < 4; i = i + 1) {
        int j;
        j = 0;
        while (j < 3) {
            if (i == 2 && j == 1) {
                total = total + 10;
            } else {
                total = total + 1;
            }
            j = j + 1;
        }
    }
    printf(total);
    return 0;
}
