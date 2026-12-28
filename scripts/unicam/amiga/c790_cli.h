/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * ASCII command matching, independent of the guest locale and libc extensions.
 */
#ifndef C790_CLI_H
#define C790_CLI_H

static inline unsigned char c790_cli_upper(unsigned char c)
{
    return c>='a' && c<='z' ? (unsigned char)(c-'a'+'A') : c;
}

static inline int c790_cli_match(const char *arg,const char *command)
{
    while(*arg && *command) {
        if(c790_cli_upper((unsigned char)*arg++)!=
           c790_cli_upper((unsigned char)*command++)) return 0;
    }
    return *arg==0 && *command==0;
}
#endif
