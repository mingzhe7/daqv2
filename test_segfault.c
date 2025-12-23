#include <stdio.h>
#include <stdlib.h>

int main() {
    printf("测试程序：即将触发段错误...\n");
    printf("如果配置正确，应该会生成 core dump 文件\n");
    
    // 故意触发段错误
    int *p = NULL;
    *p = 42;
    
    return 0;
}
