#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../../include/ui.h"
#include "transfert.h"
#include <getopt.h> 
#include <netdb.h>
#include <termios.h>

#define SERVER_PORT 8888
#define MESSAGE_LEN 1024
#define FILE_NAME_LEN 255
#define CWD_SIZE 4096
#define CWD_RESPONSE_SIZE (CWD_SIZE + 6)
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

static void free_server_files(UIFileEntry *files, size_t count)
{
	if (files == NULL) {
		return;
	}
	for (size_t i = 0; i < count; ++i) {
		free(files[i].name);
	}
	free(files);
}

/* Recupere les entrees distantes pour les afficher dans le panneau serveur. */
static int receive_server_files(int sock, UIFileEntry **files,
				int *file_count)
{
	char response[MESSAGE_LEN];
	char *end;
	unsigned long parsed_count;
	int count;

	if (receive_line(sock, response, sizeof(response)) < 0) {
		fprintf(stderr, "Reception de la liste distante impossible.\n");
		return -1;
	}
	if (strncmp(response, "550 ", 4) == 0) {
		fprintf(stderr, "Serveur: %s\n", response);
		return -1;
	}
	if (strncmp(response, "LIST ", 5) != 0) {
		fprintf(stderr, "Reponse invalide du serveur pour la liste distante.\n");
		return -1;
	}
	if (response[5] == '\0') {
		fprintf(stderr, "Nombre d'elements invalide dans la liste distante.\n");
		return -1;
	}
	for (char *p = response + 5; *p != '\0'; ++p) {
		if (*p < '0' || *p > '9') {
			fprintf(stderr, "Nombre d'elements invalide dans la liste distante.\n");
			return -1;
		}
	}

	errno = 0;
	parsed_count = strtoul(response + 5, &end, 10);
	if (errno == ERANGE || *end != '\0' || parsed_count > INT_MAX) {
		fprintf(stderr, "Nombre d'elements invalide dans la liste distante.\n");
		return -1;
	}
	count = (int)parsed_count;
	*files = calloc((size_t)count, sizeof(**files));
	if (count > 0 && *files == NULL) {
		perror("Allocation de la liste distante impossible");
		return -1;
	}

	for (int i = 0; i < count; ++i) {
		uint8_t type;
		uint32_t network_size[2];
		uint32_t network_name_length;
		uint32_t name_length;

		if (receive_all(sock, &type, sizeof(type)) < 0 ||
		    receive_all(sock, network_size, sizeof(network_size)) < 0 ||
		    receive_all(sock, &network_name_length,
				sizeof(network_name_length)) < 0) {
			fprintf(stderr, "Reception d'une entree distante impossible.\n");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}
		name_length = ntohl(network_name_length);
		if (name_length == 0 || name_length > FILE_NAME_LEN) {
			fprintf(stderr, "Nom invalide dans la liste distante.\n");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}

		(*files)[i].name = malloc((size_t)name_length + 1);
		if ((*files)[i].name == NULL) {
			perror("Allocation d'un nom distant impossible");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}
		if (receive_all(sock, (*files)[i].name, name_length) < 0 ||
		    memchr((*files)[i].name, '\0', name_length) != NULL) {
			fprintf(stderr, "Reception d'un nom distant invalide.\n");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}
		(*files)[i].name[name_length] = '\0';
		(*files)[i].type = (char)type;
		(*files)[i].size =
			((uint64_t)ntohl(network_size[0]) << 32) |
			(uint64_t)ntohl(network_size[1]);
		if ((*files)[i].type != 'D' && (*files)[i].type != 'F' &&
		    (*files)[i].type != 'L') {
			(*files)[i].type = '?';
		}
	}

	*file_count = count;
	return 0;
}

/* Actualise le panneau serveur apres un envoi depuis l'interface. */
static int refresh_server_files(int sock, UIFileEntry **files, int *file_count)
{
	static const char list_command[] = "LIST\n";
	UIFileEntry *updated_files = NULL;
	int updated_count = 0;

	if (send_all(sock, list_command, sizeof(list_command) - 1) < 0) {
		perror("Actualisation de la liste distante impossible");
		return -1;
	}
	if (receive_server_files(sock, &updated_files, &updated_count) < 0) {
		return -1;
	}

	free_server_files(*files, (size_t)*file_count);
	*files = updated_files;
	*file_count = updated_count;
	return 0;
}

static const char *file_name_from_path(const char *path)
{
	const char *file_name = path;
	const char *separator = strrchr(path, '/');
	const char *windows_separator = strrchr(path, '\\');

	if (separator != NULL && separator + 1 > file_name) {
		file_name = separator + 1;
	}
	if (windows_separator != NULL && windows_separator + 1 > file_name) {
		file_name = windows_separator + 1;
	}
	return file_name;
}

static int append_transfer_log(const char *path, int64_t file_size,
			       const char *status, time_t sent_at);

static int upload_file(int sock, const char *path, UIUploadMode ui_mode,
                       UILogMessage log_message, void *log_context)
{
	FILE *input;
	struct stat file_info;
	const char *file_name;
	char encoded_name[FILE_NAME_LEN + 1];
	char command[MESSAGE_LEN];
	char response[MESSAGE_LEN];
	char log_text[MESSAGE_LEN + sizeof("Serveur: ")];
	transfer_mode mode;
	int command_length;
	time_t sent_at = time(NULL);

	if (ui_mode == UI_UPLOAD_RAW) {
		mode = MODE_BRUT;
	} else if (ui_mode == UI_UPLOAD_COMPRESSED) {
		mode = MODE_COMPRESSE;
	} else {
		fprintf(stderr, "Mode de transfert invalide.\n");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text), "Mode de transfert invalide");
			log_message(log_context, log_text);
			if (append_transfer_log(path, -1, log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		return 0;
	}

	input = fopen(path, "rb");
	if (input == NULL) {
		perror("Impossible d'ouvrir le fichier");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text), "Fichier local inaccessible");
			log_message(log_context, log_text);
			if (append_transfer_log(path, -1, log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		return 0;
	}
	if (fstat(fileno(input), &file_info) < 0 || !S_ISREG(file_info.st_mode) ||
	    file_info.st_size < 0) {
		fprintf(stderr, "La source doit etre un fichier regulier lisible.\n");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text),
				 "La source doit etre un fichier regulier lisible");
			log_message(log_context, log_text);
			if (append_transfer_log(path, -1, log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		fclose(input);
		return 0;
	}

	file_name = file_name_from_path(path);
	if (transfer_path_encode(file_name, encoded_name,
				 sizeof(encoded_name)) < 0) {
		fprintf(stderr, "Nom refuse: utilisez un nom simple sans espaces.\n");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text),
				 "Nom refuse pour le transfert");
			log_message(log_context, log_text);
			if (append_transfer_log(path, (int64_t)file_info.st_size,
						log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		fclose(input);
		return 0;
	}

	command_length = snprintf(command, sizeof(command), "PUT %c %" PRIu64
				  " %s\n", (char)mode,
				  (uint64_t)file_info.st_size, encoded_name);
	if (command_length < 0 || (size_t)command_length >= sizeof(command)) {
		errno = EMSGSIZE;
		perror("Envoi de la commande impossible");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text),
				 "Commande de transfert invalide");
			log_message(log_context, log_text);
			if (append_transfer_log(path, (int64_t)file_info.st_size,
						log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		fclose(input);
		return -1;
	}
	sent_at = time(NULL);
	if (send_all(sock, command, (size_t)command_length) < 0) {
		perror("Envoi de la commande impossible");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text),
				 "Envoi de la commande impossible");
			log_message(log_context, log_text);
			if (append_transfer_log(path, (int64_t)file_info.st_size,
						log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		fclose(input);
		return -1;
	}

	if (receive_line(sock, response, sizeof(response)) < 0) {
		perror("Reception de la reponse impossible");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text),
				 "Reception de la reponse impossible");
			log_message(log_context, log_text);
			if (append_transfer_log(path, (int64_t)file_info.st_size,
						log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		fclose(input);
		return 0;
	}
	if (log_message != NULL) {
		snprintf(log_text, sizeof(log_text), "Serveur: %s", response);
		log_message(log_context, log_text);
	}
	if (strncmp(response, "150 ", 4) != 0) {
		if (log_message != NULL &&
		    append_transfer_log(path, (int64_t)file_info.st_size,
					log_text, sent_at) < 0) {
			perror("Ecriture du journal impossible");
		}
		fclose(input);
		return -1;
	}

	fclose(input);

	int transfer_result = transfer_send_file(sock, path, mode);
	if (transfer_result != TRANSFER_OK) {
		if (transfer_result == TRANSFER_ERR_LOCAL) {
			fprintf(stderr, "Lecture ou compression du fichier impossible.\n");
			snprintf(log_text, sizeof(log_text),
				 "Lecture ou compression du fichier impossible");
		} else {
			fprintf(stderr, "Envoi du fichier impossible.\n");
			snprintf(log_text, sizeof(log_text), "Envoi du fichier impossible");
		}
		if (log_message != NULL) {
			log_message(log_context, log_text);
			if (append_transfer_log(path, (int64_t)file_info.st_size,
						log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		(void)shutdown(sock, SHUT_RDWR);
		return -1;
	}

	if (receive_line(sock, response, sizeof(response)) < 0) {
		perror("Reception du resultat impossible");
		if (log_message != NULL) {
			snprintf(log_text, sizeof(log_text),
				 "Reception du resultat impossible");
			log_message(log_context, log_text);
			if (append_transfer_log(path, (int64_t)file_info.st_size,
						log_text, sent_at) < 0) {
				perror("Ecriture du journal impossible");
			}
		}
		return -1;
	}
	if (log_message != NULL) {
		snprintf(log_text, sizeof(log_text), "Serveur: %s", response);
		log_message(log_context, log_text);
		if (append_transfer_log(path, (int64_t)file_info.st_size,
					log_text, sent_at) < 0) {
			perror("Ecriture du journal impossible");
		}
	}
	return 0;
}

static int append_transfer_log(const char *path, int64_t file_size,
			       const char *status, time_t sent_at)
{
	static int header_written;
	static const char *units[] = {"B", "K", "M", "G", "T", "P", "E"};
	const size_t unit_count = sizeof(units) / sizeof(units[0]);
	char date_text[11];
	char time_text[9];
	char size_text[32];
	struct tm local_time;
	FILE *log_file;
	double readable_size;
	size_t unit = 0;

	if (path == NULL || status == NULL) {
		errno = EINVAL;
		return -1;
	}
	if (sent_at == (time_t)-1) {
		sent_at = time(NULL);
	}
	if (sent_at == (time_t)-1) {
		if (errno == 0) {
			errno = EIO;
		}
		return -1;
	}
	if (localtime_r(&sent_at, &local_time) == NULL) {
		return -1;
	}
	if (strftime(date_text, sizeof(date_text), "%d/%m/%Y", &local_time) == 0 ||
	    strftime(time_text, sizeof(time_text), "%H:%M:%S", &local_time) == 0) {
		errno = EOVERFLOW;
		return -1;
	}

	if (file_size < 0) {
		snprintf(size_text, sizeof(size_text), "Inconnu");
	} else {
		readable_size = (double)file_size;
		while (readable_size >= 1024.0 && unit + 1 < unit_count) {
			readable_size /= 1024.0;
			++unit;
		}
		if (unit == 0) {
			snprintf(size_text, sizeof(size_text), "%" PRIu64 " B",
				 (uint64_t)file_size);
		} else {
			snprintf(size_text, sizeof(size_text), "%.1f %sB",
				 readable_size, units[unit]);
		}
	}

	log_file = fopen("log", "a");
	if (log_file == NULL) {
		return -1;
	}
	if (!header_written) {
		if (fputc('\n', log_file) == EOF ||
		    fprintf(log_file, "[%s - %s]\n", date_text, time_text) < 0) {
			int saved_errno = errno == 0 ? EIO : errno;

			fclose(log_file);
			errno = saved_errno;
			return -1;
		}
		header_written = 1;
	}
	if (fprintf(log_file, "'%s' | %s | %s | '%s'\n", path, size_text,
		    time_text, status) < 0) {
		int saved_errno = errno == 0 ? EIO : errno;

		fclose(log_file);
		errno = saved_errno;
		return -1;
	}
	if (fclose(log_file) != 0) {
		return -1;
	}
	return 0;
}

struct client_options {
	const char *server;
	const char *port;
	const char *password;
	const char *source;
	char action; /* 'u', 'z', 'd', 'r' ou 0 */
	int interactive;
};

static void print_usage(FILE *out, const char *program)
{
	fprintf(out, "Usage: %s [-s serveur] [-P port] [-p mdp] [-i]\n"
		"       [-u | -z | -d | -r] [-f chemin] [elements...]\n"
		"  -h --help  -s --server  -P --port  -p --password  -f --source\n"
		"  -u --upload  -z --compress  -d --download  -r --remove\n"
		"  -i --interactive\n", program);
}

static int parse_options(int argc, char *argv[], struct client_options *options)
{
	static const struct option long_options[] = {
		{"help", no_argument, NULL, 'h'},
		{"server", required_argument, NULL, 's'},
		{"port", required_argument, NULL, 'P'},
		{"password", required_argument, NULL, 'p'},
		{"source", required_argument, NULL, 'f'},
		{"upload", no_argument, NULL, 'u'},
		{"compress", no_argument, NULL, 'z'},
		{"download", no_argument, NULL, 'd'},
		{"remove", no_argument, NULL, 'r'},
		{"interactive", no_argument, NULL, 'i'},
		{NULL, 0, NULL, 0}
	};
	int option;

	while ((option = getopt_long(argc, argv, "hs:P:p:f:uzdri",
				     long_options, NULL)) != -1) {
		switch (option) {
		case 'h':
			print_usage(stdout, argv[0]);
			exit(0);
		case 's': options->server = optarg; break;
		case 'P': options->port = optarg; break;
		case 'p': options->password = optarg; break;
		case 'f': options->source = optarg; break;
		case 'i': options->interactive = 1; break;
		case 'u':
		case 'z':
		case 'd':
		case 'r':
			if (options->action != 0 && options->action != option) {
				return -1; /* actions incompatibles */
			}
			options->action = (char)option;
			break;
		default:
			return -1;
		}
	}
	if (options->action != 0 && options->source == NULL) {
		return -1;
	}
	if (options->action == 'd' && optind == argc) {
		return -1; /* rien à télécharger */
	}
	return 0;
}

static int connect_to_server(const char *server, const char *port)
{
	struct addrinfo hints = {0};
	struct addrinfo *list, *item;
	int sock = -1;

	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(server, port, &hints, &list) != 0) {
		return -1;
	}
	for (item = list; item != NULL; item = item->ai_next) {
		sock = socket(item->ai_family, item->ai_socktype, item->ai_protocol);
		if (sock < 0) {
			continue;
		}
		if (connect(sock, item->ai_addr, item->ai_addrlen) == 0) {
			break;
		}
		close(sock);
		sock = -1;
	}
	freeaddrinfo(list);
	return sock;
}

static int authenticate(int sock, const char *password)
{
	for (int attempt = 0; attempt < 3; ++attempt) {
		char typed[256];
		char line[MESSAGE_LEN];
		const char *secret = password;

		if (secret == NULL) { /* saisie sans écho */
			struct termios old, hidden;
			int is_terminal = tcgetattr(STDIN_FILENO, &old) == 0;
			char *result;

			if (is_terminal) {
				hidden = old;
				hidden.c_lflag &= ~ECHO;
				tcsetattr(STDIN_FILENO, TCSAFLUSH, &hidden);
			}
			printf("Mot de passe : ");
			fflush(stdout);
			result = fgets(typed, sizeof(typed), stdin);
			if (is_terminal) {
				tcsetattr(STDIN_FILENO, TCSAFLUSH, &old);
			}
			putchar('\n');
			if (result == NULL) {
				return -1;
			}
			typed[strcspn(typed, "\n")] = '\0';
			secret = typed;
		}

		int length = snprintf(line, sizeof(line), "AUTH %s\n", secret);

		if (length < 0 || (size_t)length >= sizeof(line) ||
		    send_all(sock, line, (size_t)length) < 0 ||
		    receive_line(sock, line, sizeof(line)) < 0) {
			return -1;
		}
		if (strncmp(line, "230 ", 4) == 0) {
			return 0;
		}
		fprintf(stderr, "Serveur: %s\n", line);
		if (password != NULL) {
			break; /* inutile de renvoyer le même */
		}
	}
	return -1;
}

int main(int argc, char *argv[])
{
	int sock;
	char path[MESSAGE_LEN];
	char cwd_response[CWD_RESPONSE_SIZE];
	char server_cwd[CWD_SIZE];
	UIFileEntry *server_files = NULL;
	int server_file_count = 0;
	struct client_options options = {"127.0.0.1", "2121", NULL, NULL, 0, 0};

	if (parse_options(argc, argv, &options) < 0) {
		print_usage(stderr, argv[0]);
		return 1;
	}
	sock = connect_to_server(options.server, options.port);
	if (sock < 0) {
		fprintf(stderr, "Connexion au serveur impossible.\n");
		return 1;
	}

	if (authenticate(sock, options.password) < 0) {
		close(sock);
		return 1;
	}

	if (receive_line(sock, cwd_response, sizeof(cwd_response)) < 0) {
		fprintf(stderr, "Reception du repertoire courant du serveur impossible.\n");
		close(sock);
		return 1;
	}
	if (strncmp(cwd_response, "CWD ", 4) != 0 ||
	    strlen(cwd_response + 4) >= sizeof(server_cwd)) {
		fprintf(stderr, "Reponse invalide du serveur pour son repertoire courant.\n");
		close(sock);
		return 1;
	}
	strcpy(server_cwd, cwd_response + 4);

	{
		static const char list_command[] = "LIST\n";

		/* La liste recue est transmise a l'interface ncurses ci-dessous. */
		if (send_all(sock, list_command, sizeof(list_command) - 1) < 0) {
			perror("Envoi de la commande LIST impossible");
			close(sock);
			return 1;
		}
		if (receive_server_files(sock, &server_files,
					 &server_file_count) < 0) {
			close(sock);
			return 1;
		}
	}
	//IMPLEMENTER GETOPT AVEC --log POUR SET log=1 ou log=0 par défaut !!!!!
	int log =1;
	ui_init(server_cwd, options.server, atoi(options.port), sock, server_files,
		server_file_count, upload_file, refresh_server_files, log);
	free_server_files(server_files, (size_t)server_file_count);
	//





	printf("Connecte au serveur sur le port %s.\n", options.port);
	while (1) {
		size_t length;

		printf("Fichier a envoyer (q pour quitter): ");
		fflush(stdout);
		if (fgets(path, sizeof(path), stdin) == NULL) {
			break;
		}
		length = strlen(path);
		while (length > 0 &&
		       (path[length - 1] == '\n' || path[length - 1] == '\r')) {
			path[--length] = '\0';
		}
		if (strcmp(path, "q") == 0) {
			static const char quit_command[] = "QUIT\n";
			char response[MESSAGE_LEN];

			if (send_all(sock, quit_command, sizeof(quit_command) - 1) == 0 &&
			    receive_line(sock, response, sizeof(response)) == 0) {
				printf("Serveur: %s\n", response);
			}
			break;
		}
		if (length == 0) {
			continue;
		}
		if (upload_file(sock, path, UI_UPLOAD_RAW, NULL, NULL) < 0) {
			break;
		}
	}

	close(sock);
	return 0;
}
