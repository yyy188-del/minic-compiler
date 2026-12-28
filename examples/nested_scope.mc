int main() {
    int x;
    x = 10;
    {
        int y;
        y = x + 1;
        {
            int x;
            x = y + 1;
            printf(x);
        }
        printf(y);
    }
    printf(x);
    return 0;
}
