int main() {
    int x, a, b, c, d, e, sum;
    scanf(&x);
    a = x + 1;
    b = x + 2;
    c = x + 3;
    d = x + 4;
    e = x + 5;
    sum = a + b + c + d + e;
    printf(sum);
    if (sum > 0) {
        sum = sum / b;
    }
    printf(sum);
    return 0;
}
