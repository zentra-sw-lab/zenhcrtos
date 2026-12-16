#ifdef HC_RTOS
#include <iwlib.h>

#define KILO    1e3
#define MEGA    1e6
#define GIGA    1e9

#define BUFFER_LEN (1024)
             
/*------------------------------------------------------------------*/
/*
* Execute a private command on the interface
*/
static int
set_private_cmd(int     skfd,         /* Socket */
                char    *args[],      /* Command line args */
                int     count,        /* Args count */
                char    *ifname,      /* Dev name */
                char    *cmdname,     /* Command name */
                iwprivargs     *priv,     /* Private ioctl description */
                int     priv_num,         /* Number of descriptions */
                char    *resp)        /* Resp string of ioctl */
{
    struct iwreq  wrq;
    //u_char     buffer[4096]; /* Only that big in v25 and later */
    u_char    buffer[BUFFER_LEN]; /* Only that big in v25 and later */
    int       i = 0; /* Start with first command arg */
    int       k; /* Index in private description table */
    int       temp;
    int       subcmd = 0; /* sub-ioctl index */
    int       offset = 0; /* Space for sub-ioctl index */

    /* Check if we have a token index.
    * Do it now so that sub-ioctl takes precedence, and so that we
    * don't have to bother with it later on... */
    if ((count >= 1) && (sscanf(args[0], "[%i]", &temp) == 1))
    {
        subcmd = temp;
        args++;
        count--;
    }

    /* Search the correct ioctl */
    k = -1;
    while ((++k < priv_num) && strcmp(priv[k].name, cmdname));

    /* If not found... */
    if (k == priv_num)
    {
        fprintf(stderr, "Invalid command : %s\n", cmdname);
        return (-1);
    }

    /* Watch out for sub-ioctls ! */
    if (priv[k].cmd < SIOCDEVPRIVATE)
    {
        int j = -1;

        /* Find the matching *real* ioctl */
        while ((++j < priv_num) && ((priv[j].name[0] != '\0') ||
                                    (priv[j].set_args != priv[k].set_args) ||
                                    (priv[j].get_args != priv[k].get_args)));

        /* If not found... */
        if (j == priv_num)
        {
            fprintf(stderr, "Invalid private ioctl definition for : %s\n", cmdname);
            return (-1);
        }

        /* Save sub-ioctl number */
        subcmd = priv[k].cmd;
        /* Reserve one int (simplify alignment issues) */
        offset = sizeof(__u32);
        /* Use real ioctl definition from now on */
        k = j;

        //hccast_log(LL_SPEW, "<mapping sub-ioctl %s to cmd 0x%X-%d>\n", cmdname, priv[k].cmd, subcmd);
    }

    /* If we have to set some data */
    if ((priv[k].set_args & IW_PRIV_TYPE_MASK) && (priv[k].set_args & IW_PRIV_SIZE_MASK))
    {
        switch (priv[k].set_args & IW_PRIV_TYPE_MASK)
        {
        case IW_PRIV_TYPE_BYTE:
            /* Number of args to fetch */
            wrq.u.data.length = count;
            if (wrq.u.data.length > (priv[k].set_args & IW_PRIV_SIZE_MASK))
                wrq.u.data.length = priv[k].set_args & IW_PRIV_SIZE_MASK;

            /* Fetch args */
            for (; i < wrq.u.data.length; i++)
            {
                sscanf(args[i], "%i", &temp);
                buffer[i] = (char) temp;
            }
            break;

        case IW_PRIV_TYPE_INT:
            /* Number of args to fetch */
            wrq.u.data.length = count;
            if (wrq.u.data.length > (priv[k].set_args & IW_PRIV_SIZE_MASK))
                wrq.u.data.length = priv[k].set_args & IW_PRIV_SIZE_MASK;

            /* Fetch args */
            for (; i < wrq.u.data.length; i++)
            {
                sscanf(args[i], "%i", &temp);
                ((__s32 *) buffer)[i] = (__s32) temp;
            }
            break;

        case IW_PRIV_TYPE_CHAR:
            if (i < count)
            {
                /* Size of the string to fetch */
                wrq.u.data.length = strlen(args[i]) + 1;
                if (wrq.u.data.length > (priv[k].set_args & IW_PRIV_SIZE_MASK))
                    wrq.u.data.length = priv[k].set_args & IW_PRIV_SIZE_MASK;

                /* Fetch string */
                memcpy(buffer, args[i], wrq.u.data.length);
                buffer[sizeof(buffer) - 1] = '\0';
                i++;
            }
            else
            {
                wrq.u.data.length = 1;
                buffer[0] = '\0';
            }
            break;

        case IW_PRIV_TYPE_FLOAT:
            /* Number of args to fetch */
            wrq.u.data.length = count;
            if (wrq.u.data.length > (priv[k].set_args & IW_PRIV_SIZE_MASK))
                wrq.u.data.length = priv[k].set_args & IW_PRIV_SIZE_MASK;

            /* Fetch args */
            for (; i < wrq.u.data.length; i++)
            {
                double freq;
                if (sscanf(args[i], "%lg", &(freq)) != 1)
                {
                    printf("Invalid float [%s]...\n", args[i]);
                    return (-1);
                }
                if (strchr(args[i], 'G')) freq *= GIGA;
                if (strchr(args[i], 'M')) freq *= MEGA;
                if (strchr(args[i], 'k')) freq *= KILO;
                sscanf(args[i], "%i", &temp);
                iw_float2freq(freq, ((struct iw_freq *) buffer) + i);
            }
            break;

        case IW_PRIV_TYPE_ADDR:
            /* Number of args to fetch */
            wrq.u.data.length = count;
            if (wrq.u.data.length > (priv[k].set_args & IW_PRIV_SIZE_MASK))
                wrq.u.data.length = priv[k].set_args & IW_PRIV_SIZE_MASK;

            /* Fetch args */
            for (; i < wrq.u.data.length; i++)
            {
                if (iw_in_addr(skfd, ifname, args[i], ((struct sockaddr *) buffer) + i) < 0)
                {
                    printf("Invalid address [%s]...\n", args[i]);
                    return (-1);
                }
            }
            break;

        default:
            fprintf(stderr, "Not implemented...\n");
            return (-1);
        }

        if ((priv[k].set_args & IW_PRIV_SIZE_FIXED) &&
                (wrq.u.data.length != (priv[k].set_args & IW_PRIV_SIZE_MASK)))
        {
            printf("The command %s needs exactly %d argument(s)...\n", cmdname, priv[k].set_args & IW_PRIV_SIZE_MASK);
            return (-1);
        }
    }   /* if args to set */
    else
    {
        wrq.u.data.length = 0L;
    }

    strncpy(wrq.ifr_name, ifname, IFNAMSIZ);

    /* Those two tests are important. They define how the driver
    * will have to handle the data */
    if ((priv[k].set_args & IW_PRIV_SIZE_FIXED) &&
            ((iw_get_priv_size(priv[k].set_args) + offset) <= IFNAMSIZ))
    {
        /* First case : all SET args fit within wrq */
        if (offset)
            wrq.u.mode = subcmd;
        memcpy(wrq.u.name + offset, buffer, IFNAMSIZ - offset);
    }
    else
    {
        if ((priv[k].set_args == 0) &&
                (priv[k].get_args & IW_PRIV_SIZE_FIXED) &&
                (iw_get_priv_size(priv[k].get_args) <= IFNAMSIZ))
        {
            /* Second case : no SET args, GET args fit within wrq */
            if (offset)
                wrq.u.mode = subcmd;
        }
        else
        {
            /* Third case : args won't fit in wrq, or variable number of args */
            wrq.u.data.pointer = (caddr_t) buffer;
            wrq.u.data.flags = subcmd;
        }
    }

    /* Perform the private ioctl */
    if (ioctl(skfd, priv[k].cmd, &wrq) < 0)
    {
        fprintf(stderr, "Interface doesn't accept private ioctl...\n");
        fprintf(stderr, "%s (%X): %s\n", cmdname, priv[k].cmd, strerror(errno));
        return (-1);
    }

    /* If we have to get some data */
    if ((priv[k].get_args & IW_PRIV_TYPE_MASK) && (priv[k].get_args & IW_PRIV_SIZE_MASK))
    {
        int j;
        int n = 0; /* number of args */

        // printf("%-8.16s    %s:", ifname, cmdname);

        /* Check where is the returned data */
        if ((priv[k].get_args & IW_PRIV_SIZE_FIXED) &&
                (iw_get_priv_size(priv[k].get_args) <= IFNAMSIZ))
        {
            memcpy(buffer, wrq.u.name, IFNAMSIZ);
            n = priv[k].get_args & IW_PRIV_SIZE_MASK;
        }
        else
            n = wrq.u.data.length;

        if (resp) memcpy(resp, wrq.u.data.pointer, n);
    }   /* if args to set */

    return (0);
}

/*------------------------------------------------------------------*/
/*
* Execute a private command on the interface
*/
static inline int
set_private(int     skfd,       /* Socket */
            char    *args[],    /* Command line args */
            int     count,      /* Args count */
            char    *ifname,    /* Dev name */
            char    *resp)      /* Resp string */
{
    iwprivargs   *priv;
    int number;       /* Max of private ioctl */
    int ret;

    /* Read the private ioctls */
    number = iw_get_priv_info(skfd, ifname, &priv);

    /* Is there any ? */
    if (number <= 0)
    {
        /* Should I skip this message ? */
        fprintf(stderr, "%-8.16s  no private ioctls.\n\n", ifname);
        if (priv)
            free(priv);

        return (-2);
    }

    /* Do it */
    ret = set_private_cmd(skfd, args + 1, count - 1, ifname, args[0], priv, number, resp);

    free(priv);
    return (ret);
}

int iwpriv_cmd(int argc, char **argv, char *resp)
{
    int skfd;       /* generic raw socket desc. */
    int goterr = 0;

    /* Create a channel to the NET kernel. */
    if ((skfd = iw_sockets_open()) < 0)
    {
        perror("socket");
        return (-1);
    }

    //if(argc == 1)
    if (argc >= 1)
    {
        //iw_enum_devices(skfd, &print_priv_info, NULL, 0);
        goterr = set_private(skfd, argv + 2, argc - 2, argv[1], resp);
    }

    /* Close the socket. */
    iw_sockets_close(skfd);

    return (goterr);
}

#else /* HC_LINUX */

int iwpriv_cmd(int argc, char **argv, char *resp)
{
    return -1;
}

#endif /* HC_RTOS */
