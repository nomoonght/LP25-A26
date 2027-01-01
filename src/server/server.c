#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../include/transfert.h"
#include "../../include/ftp.h"
#include <getopt.h>
#include <signal.h>
#include <stdarg.h>
#include <time.h>

#define MESSAGE_LEN 1024
#define FILE_NAME_LEN 255
#define CWD_SIZE 4096
#define CWD_RESPONSE_SIZE (CWD_SIZE + 6)

static void log_event(const char *format, ...);

static int send_all(int sock, const void *buffer, size_t length)
{
	const unsigned char *data = buffer;
	size_t sent = 0;

	while (sent < length) {
		ssize_t result = send(sock, data + sent, length - sent, MSG_NOSIGNAL);

		if (result < 0 && errno == EINTR) {
			continue;
		}
		if (result <= 0) {
			return -1;
		}
		sent += (size_t)result;
	}
	return 0;
}

static int receive_all(int sock, void *buffer, size_t length)
{
	unsigned char *data = buffer;
	size_t received = 0;

	while (received < length) {
		ssize_t result = recv(sock, data + received, length - received, 0);

		if (result < 0 && errno == EINTR) {
			continue;
		}
		if (result <= 0) {
			return -1;
		}
		received += (size_t)result;
	}
	return 0;
}

static int receive_line(int sock, char *line, size_t capacity)
{
	size_t length = 0;

	while (length + 1 < capacity) {
		char character;

		if (receive_all(sock, &character, 1) < 0) {
			return -1;
		}
		if (character == '\n') {
			line[length] = '\0';
			return 0;
		}
		line[length++] = character;
	}
	errno = EMSGSIZE;
	return -1;
}

/* Envoie les noms, types et tailles affiches dans le panneau serveur. */
static int send_directory_listing(int sock, const char *directory_path)
{
	struct dirent **entries;
	int total = scandir(directory_path, &entries, NULL, alphasort);
	char response[MESSAGE_LEN];
	int response_length;

	if (total < 0) {
		const char error_response[] = "550 Liste distante impossible\n";

		log_event("LIST refuse : %s", strerror(errno));
		return send_all(sock, error_response, sizeof(error_response) - 1);
	}

	for (int i = 0; i < total; ++i) {
		if (strlen(entries[i]->d_name) > FILE_NAME_LEN) {
			const char error_response[] = "550 Nom distant trop long\n";

			send_all(sock, error_response, sizeof(error_response) - 1);
			for (int j = 0; j < total; ++j) {
				free(entries[j]);
			}
			free(entries);
			return -1;
		}
	}

	response_length = snprintf(response, sizeof(response), "LIST %d\n", total);
	if (response_length < 0 || (size_t)response_length >= sizeof(response) ||
	    send_all(sock, response, (size_t)response_length) < 0) {
		log_event("Erreur : envoi du nombre d'elements");
		for (int i = 0; i < total; ++i) {
			free(entries[i]);
		}
		free(entries);
		return -1;
	}

	for (int i = 0; i < total; ++i) {
		char entry_path[CWD_SIZE + FILE_NAME_LEN + 2];
		struct stat file_info;
		uint8_t type = '?';
		uint32_t network_size[2] = {0, 0};
		uint32_t network_name_length =
			htonl((uint32_t)strlen(entries[i]->d_name));
		size_t name_length = strlen(entries[i]->d_name);
		int path_length = snprintf(entry_path, sizeof(entry_path), "%s/%s",
					   directory_path, entries[i]->d_name);

		if (path_length >= 0 && (size_t)path_length < sizeof(entry_path) &&
		    lstat(entry_path, &file_info) == 0) {
			if (file_info.st_size >= 0) {
				uint64_t file_size = (uint64_t)file_info.st_size;

				network_size[0] = htonl((uint32_t)(file_size >> 32));
				network_size[1] = htonl((uint32_t)file_size);
			}
			if (S_ISDIR(file_info.st_mode)) {
				type = 'D';
			} else if (S_ISREG(file_info.st_mode)) {
				type = 'F';
			} else if (S_ISLNK(file_info.st_mode)) {
				type = 'L';
			}
		}

		if (send_all(sock, &type, sizeof(type)) < 0 ||
		    send_all(sock, network_size, sizeof(network_size)) < 0 ||
		    send_all(sock, &network_name_length,
			     sizeof(network_name_length)) < 0 ||
		    send_all(sock, entries[i]->d_name, name_length) < 0) {
			log_event("Erreur : envoi d'une entree");
			for (int j = 0; j < total; ++j) {
				free(entries[j]);
			}
			free(entries);
			return -1;
		}
	}

	for (int i = 0; i < total; ++i) {
		free(entries[i]);
	}
	free(entries);
	return 0;
}

static int valid_file_name(const char *file_name)
{
	size_t length = strlen(file_name);

	if (length == 0 || length > FILE_NAME_LEN ||
	    strcmp(file_name, ".") == 0 || strcmp(file_name, "..") == 0) {
		return 0;
	}
	for (size_t i = 0; i < length; ++i) {
		unsigned char character = (unsigned char)file_name[i];

		if (character <= 0x20 || character == 0x7f ||
		    character == '/' || character == '\\') {
			return 0;
		}
	}
	return 1;
}

static int parse_put_command(const char *line, transfer_mode *mode,
			     uint64_t *file_size, char *file_name)
{
	char mode_text[2];
	char size_text[32];
	char encoded_name[FILE_NAME_LEN + 1];
	char *end;
	int consumed = 0;
	unsigned long long parsed_size;

	if (sscanf(line, "PUT %1s %31s %255s%n", mode_text, size_text,
		   encoded_name, &consumed) != 3 ||
	    line[consumed] != '\0') {
		return -1;
	}
	if (mode_text[0] == MODE_BRUT) {
		*mode = MODE_BRUT;
	} else if (mode_text[0] == MODE_COMPRESSE) {
		*mode = MODE_COMPRESSE;
	} else {
		return -1;
	}
	if (transfer_path_decode(encoded_name, file_name,
				 FILE_NAME_LEN + 1) < 0 ||
	    !valid_file_name(file_name)) {
		return -1;
	}
	for (size_t i = 0; size_text[i] != '\0'; ++i) {
		if (!isdigit((unsigned char)size_text[i])) {
			return -1;
		}
	}
	errno = 0;
	parsed_size = strtoull(size_text, &end, 10);
	if (errno == ERANGE || *end != '\0') {
		return -1;
	}
	*file_size = (uint64_t)parsed_size;
	return 0;
}

static int receive_file(int sock, const char *file_name, transfer_mode mode,
			uint64_t file_size)
{
	const char ready_response[] = "150 Ready\n";
	const char complete_response[] = "226 Transfer complete\n";
	const char exists_response[] = "550 Fichier existant\n";
	const char local_error_response[] = "550 Ecriture du fichier impossible\n";
	const char denied_response[] = "550 Acces refuse\n";

	/* Creer un fichier exige le droit d'ecriture dans le dossier. */
	if (access(".", W_OK | X_OK) < 0) {
		log_event("PUT refuse : %s", strerror(errno));
		return send_all(sock, denied_response, sizeof(denied_response) - 1);
	}
	if (send_all(sock, ready_response, sizeof(ready_response) - 1) < 0) {
		log_event("Erreur : envoi de la confirmation");
		return -1;
	}

	int result = transfer_recv_file(sock, file_name, mode, file_size);
	if (result == TRANSFER_ERR_NET) {
		log_event("Erreur : reception du transfert");
		return -1;
	}
	if (result == TRANSFER_ERR_EXISTE) {
		log_event("Fichier deja existant : %s", file_name);
		return send_all(sock, exists_response, sizeof(exists_response) - 1);
	}
	if (result != TRANSFER_OK) {
		log_event("Erreur : ecriture de %s", file_name);
		return send_all(sock, local_error_response,
				sizeof(local_error_response) - 1);
	}
	if (send_all(sock, complete_response, sizeof(complete_response) - 1) < 0) {
		log_event("Erreur : envoi du resultat");
		return -1;
	}
	log_event("Fichier recu : %s (%" PRIu64 " octets)", file_name, file_size);
	return 0;
}

//Network
int net_listen(const char *ip, int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, ip, &addr.sin_addr);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) return -1;
    if (listen(fd, 64) < 0) return -1;
    return fd;
}
//

//Module
static void reply(ftp_client_t *client, const char *msg) {
    send_all(client->ctrl_fd, msg, strlen(msg));
}

void ftp_module_on_connect(ftp_client_t *client) {
    client->state = STATE_CONNECTED;
    client->data_fd = -1;
    strcpy(client->cwd, "/");
}

int ftp_module_handle_line(ftp_client_t *client, const char *line) {
    if (strncmp(line, "USER ", 5) == 0) {
        client->state = STATE_USER_OK;
        reply(client, "331 User ok, need password\r\n");
    } else if (strncmp(line, "PASS ", 5) == 0 && client->state == STATE_USER_OK) {
        client->state = STATE_AUTHENTICATED;
        reply(client, "230 Login successful\r\n");
    } else if (strcmp(line, "QUIT") == 0) {
        reply(client, "221 Goodbye\r\n");
        return 1; // Demande de fermeture au Network
    } else {
        reply(client, "500 Command not understood\r\n");
    }
    return 0;
}
//

static void ftp_module_init_client(ftp_client_t *client, const char *root_dir)
{
    client->state = STATE_CONNECTED;
    client->data_fd = -1;
    snprintf(client->root_dir, sizeof(client->root_dir), "%s", root_dir);
    strcpy(client->cwd, "/");
}


struct server_options {
	int port;
	const char *password;
	const char *root;
	int multi;
};

static void print_usage(FILE *out, const char *program)
{
	fprintf(out, "Usage: %s -p mdp [-P port] [-r racine] [-m]\n"
		"  -h --help  -P --port  -p --password  -r --root  -m --multi\n",
		program);
}

static int parse_options(int argc, char *argv[], struct server_options *options)
{
	static const struct option long_options[] = {
		{"help", no_argument, NULL, 'h'},
		{"port", required_argument, NULL, 'P'},
		{"password", required_argument, NULL, 'p'},
		{"root", required_argument, NULL, 'r'},
		{"multi", no_argument, NULL, 'm'},
		{NULL, 0, NULL, 0}
	};
	int option;
	char *end;
	long port;

	while ((option = getopt_long(argc, argv, "hP:p:r:m",
				     long_options, NULL)) != -1) {
		switch (option) {
		case 'h':
			print_usage(stdout, argv[0]);
			exit(0);
		case 'P':
			port = strtol(optarg, &end, 10);
			if (*end != '\0' || port < 1 || port > 65535) {
				return -1;
			}
			options->port = (int)port;
			break;
		case 'p': options->password = optarg; break;
		case 'r': options->root = optarg; break;
		case 'm': options->multi = 1; break;
		default:
			return -1;
		}
	}
	return (optind == argc && options->password != NULL) ? 0 : -1;
}

static int authenticate_client(int sock, const char *password)
{
	char line[MESSAGE_LEN];

	for (int attempt = 1; attempt <= 3; ++attempt) {
		if (receive_line(sock, line, sizeof(line)) < 0) {
			return -1;
		}
		if (strncmp(line, "AUTH ", 5) == 0 && strcmp(line + 5, password) == 0) {
			log_event("Authentification reussie");
			return send_all(sock, "230 OK\n", 7);
		}
		log_event("Authentification refusee (%d/3)", attempt);
		if (send_all(sock, "530 Refuse\n", 11) < 0) {
			return -1;
		}
	}
	return -1;
}

static volatile sig_atomic_t stop_requested = 0;
static volatile sig_atomic_t listen_fd = -1;
static volatile sig_atomic_t client_fd = -1;

/* shutdown debloque accept() et recv(), meme pendant un transfert. */
static void handle_sigint(int signal_number)
{
	int saved_errno = errno;

	(void)signal_number;
	stop_requested = 1;
	if (client_fd >= 0) {
		shutdown(client_fd, SHUT_RDWR);
	}
	if (listen_fd >= 0) {
		shutdown(listen_fd, SHUT_RDWR);
	}
	errno = saved_errno;
}

static void log_event(const char *format, ...)
{
	char date[20] = "";
	time_t now = time(NULL);
	struct tm local;
	va_list args;

	if (localtime_r(&now, &local) != NULL) {
		strftime(date, sizeof(date), "%d/%m/%Y %H:%M:%S", &local);
	}
	fprintf(stderr, "[%s] ", date);
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	fputc('\n', stderr);
}

static void serve_client(int sock, const char *password, const char *cwd)
{
	char command[MESSAGE_LEN];
	char cwd_response[CWD_RESPONSE_SIZE];
	int length;

	if (authenticate_client(sock, password) < 0) {
		log_event("Client non authentifie");
		return;
	}
	length = snprintf(cwd_response, sizeof(cwd_response), "CWD %s\n", cwd);
	if (length < 0 || (size_t)length >= sizeof(cwd_response) ||
	    send_all(sock, cwd_response, (size_t)length) < 0) {
		log_event("Erreur : envoi du repertoire courant");
		return;
	}

	while (receive_line(sock, command, sizeof(command)) == 0) {
		transfer_mode mode;
		uint64_t file_size;
		char file_name[FILE_NAME_LEN + 1];

		/* Ne jamais ecrire un mot de passe dans le journal. */
		log_event("Commande : %s",
			  strncmp(command, "AUTH ", 5) == 0 ? "AUTH ****" : command);

		if (strcmp(command, "QUIT") == 0) {
			send_all(sock, "221 Goodbye\n", 12);
			return;
		}
		if (strcmp(command, "LIST") == 0) {
			if (send_directory_listing(sock, cwd) < 0) {
				log_event("Erreur : LIST");
				return;
			}
			continue;
		}
		if (parse_put_command(command, &mode, &file_size, file_name) < 0) {
			log_event("Erreur : commande invalide");
			if (send_all(sock, "500 Commande invalide\n", 22) < 0) {
				return;
			}
			continue;
		}
		if (receive_file(sock, file_name, mode, file_size) < 0) {
			log_event("Erreur : transfert interrompu");
			return;
		}
	}
}

int main(int argc, char *argv[])
{
	int server_socket;
	int client_socket;
	int reuse_address = 1;
	struct sockaddr_in server_address;
	struct sockaddr_in client_address;
	socklen_t client_address_length = sizeof(client_address);
	char server_cwd[CWD_SIZE];

	struct server_options options = {2121, NULL, ".", 0};

	if (parse_options(argc, argv, &options) < 0) {
		print_usage(stderr, argv[0]);
		return 1;
	}
	if (chdir(options.root) < 0) {
		perror("Racine inaccessible");
		return 1;
	}

	server_socket = socket(AF_INET, SOCK_STREAM, 0);
	if (server_socket < 0) {
		perror("Creation du socket impossible");
		return 1;
	}
	if (setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &reuse_address,
		       sizeof(reuse_address)) < 0) {
		perror("Configuration du socket impossible");
		close(server_socket);
		return 1;
	}

	memset(&server_address, 0, sizeof(server_address));
	server_address.sin_family = AF_INET;
	server_address.sin_addr.s_addr = htonl(INADDR_ANY);
	server_address.sin_port = htons(options.port);

	if (bind(server_socket, (struct sockaddr *)&server_address,
		 sizeof(server_address)) < 0) {
		perror("bind impossible");
		close(server_socket);
		return 1;
	}
	if (listen(server_socket, 3) < 0) {
		perror("listen impossible");
		close(server_socket);
		return 1;
	}
	if (getcwd(server_cwd, sizeof(server_cwd)) == NULL) {
		perror("Recuperation du repertoire courant impossible");
		close(server_socket);
		return 1;
	}
	log_event("Racine : %s", server_cwd);
	log_event("Serveur en attente sur le port %d", options.port);

	struct sigaction action = {0};

	action.sa_handler = handle_sigint;
	sigemptyset(&action.sa_mask);
	listen_fd = server_socket;
	if (sigaction(SIGINT, &action, NULL) < 0) {
		perror("sigaction");
		close(server_socket);
		return 1;
	}

	while (!stop_requested) {
		char ip[INET_ADDRSTRLEN] = "?";

		client_address_length = sizeof(client_address);
		client_socket = accept(server_socket,
				       (struct sockaddr *)&client_address,
				       &client_address_length);
		if (client_socket < 0) {
			if (errno == EINTR) {
				continue;
			}
			if (!stop_requested) {
				perror("accept impossible");
			}
			break;
		}
		client_fd = client_socket;
		inet_ntop(AF_INET, &client_address.sin_addr, ip, sizeof(ip));
		log_event("Connexion de %s", ip);
		if (!stop_requested) {
			serve_client(client_socket, options.password, server_cwd);
		}
		client_fd = -1;
		close(client_socket);
		log_event("Deconnexion de %s", ip);
	}

	listen_fd = -1;
	close(server_socket);
	log_event("Serveur arrete");
	return 0;
}
