// SPDX-License-Identifier: GPL-3.0-or-later
extern int ab(void);
extern int abc(void);

int main(void)
{
    return ab() * 10 + abc();
}
