int main(){
    float x;
    char c;
    int ok;
    scanf(&x);
    c = 'A';
    x = x + 2;
    ok = x > 2 && c == 65;
    printf(x);
    printf(c + 1);
    printf(ok);
    printf(!0.0);
}
