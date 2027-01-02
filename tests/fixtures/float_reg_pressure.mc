int main() {
    float x, a, b, c, d, e, sum;
    int n;
    scanf(&x);
    scanf(&n);
    a = x + n;
    b = x + 2.0;
    c = x + 3.0;
    d = x + 4.0;
    e = x + 5.0;
    sum = a + b + c + d + e;
    printf(sum);
    if (sum > 0.0) {
        sum = sum / b;
    } else {
        sum = sum - a;
    }
    sum = sum * 2.0;
    printf(sum);
    return sum + 16.75;
}
