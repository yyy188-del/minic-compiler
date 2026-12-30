int main() {
    int x;
    x = 0;
    if (1 || (10 / x)) {
        x = 7;
    }
    printf(x);
    return 0;
}
