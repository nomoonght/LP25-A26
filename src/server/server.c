#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define SERVER_PORT 8888
#define MESSAGE_LEN 1024
#define FILE_NAME_LEN 255
#define CWD_SIZE 4096
#define CWD_RESPONSE_SIZE (CWD_SIZE + 6)
/* A choisir : conserver la meme taille de bloc que le client. */
#define BLOCK_SIZE 4096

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

		perror("Lecture du repertoire distant impossible");
		send_all(sock, error_response, sizeof(error_response) - 1);
		return -1;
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
		perror("Envoi du nombre d'elements distant impossible");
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
			perror("Envoi d'une entree distante impossible");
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

static int write_all(int file_descriptor, const void *buffer, size_t length)
{
	const unsigned char *data = buffer;
	size_t written = 0;

	while (written < length) {
		ssize_t result = write(file_descriptor, data + written, length - written);

		if (result < 0 && errno == EINTR) {
			continue;
		}
		if (result <= 0) {
			return -1;
		}
		written += (size_t)result;
	}
	return 0;
}

static int parse_put_command(const char *line, uint64_t *file_size,
			     char *file_name)
{
	char size_text[32];
	char *end;
	int consumed = 0;
	unsigned long long parsed_size;

	if (sscanf(line, "PUT %31s %255s%n", size_text, file_name, &consumed) != 2 ||
	    line[consumed] != '\0' || !valid_file_name(file_name)) {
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

static int receive_file(int sock, const char *file_name, uint64_t file_size)
{
	int file_descriptor;
	uint64_t received_total = 0;
	const char ready_response[] = "150 Ready\n";

	/* A choisir : destination serveur (le repertoire courant est provisoire). */
	/* A choisir : politique de collision (le refus d'ecraser est provisoire). */
	file_descriptor = open(file_name, O_WRONLY | O_CREAT | O_EXCL, 0666);
	if (file_descriptor < 0) {
		const char error_response[] = "550 Fichier existant ou inaccessible\n";

		if (send_all(sock, error_response, sizeof(error_response) - 1) < 0) {
			perror("Envoi du refus impossible");
			return -1;
		}
		return 0;
	}

	if (send_all(sock, ready_response, sizeof(ready_response) - 1) < 0) {
		perror("Envoi de la confirmation impossible");
		close(file_descriptor);
		unlink(file_name);
		return -1;
	}

	while (1) {
		uint32_t network_length;
		uint32_t block_length;
		unsigned char buffer[BLOCK_SIZE];

		if (receive_all(sock, &network_length, sizeof(network_length)) < 0) {
			perror("Reception de la taille du bloc impossible");
			close(file_descriptor);
			unlink(file_name);
			return -1;
		}
		block_length = ntohl(network_length);
		if (block_length == 0) {
			break;
		}
		if (block_length > BLOCK_SIZE ||
		    (uint64_t)block_length > file_size - received_total) {
			const char error_response[] = "550 Bloc invalide\n";

			send_all(sock, error_response, sizeof(error_response) - 1);
			close(file_descriptor);
			unlink(file_name);
			return -1;
		}
		if (receive_all(sock, buffer, block_length) < 0 ||
		    write_all(file_descriptor, buffer, block_length) < 0) {
			perror("Reception ou ecriture du bloc impossible");
			close(file_descriptor);
			unlink(file_name);
			return -1;
		}
		received_total += block_length;
	}

	if (received_total != file_size) {
		const char error_response[] = "550 Taille du fichier incoherente\n";

		send_all(sock, error_response, sizeof(error_response) - 1);
		close(file_descriptor);
		unlink(file_name);
		return -1;
	}
	if (close(file_descriptor) < 0) {
		const char error_response[] = "550 Ecriture du fichier impossible\n";

		perror("Fermeture du fichier impossible");
		send_all(sock, error_response, sizeof(error_response) - 1);
		unlink(file_name);
		return -1;
	}

	{
		const char complete_response[] = "226 Transfer complete\n";

		if (send_all(sock, complete_response, sizeof(complete_response) - 1) < 0) {
			perror("Envoi du resultat impossible");
			return -1;
		}
	}
	printf("Fichier recu: %s (%" PRIu64 " octets)\n", file_name,
	       received_total);
	return 0;
}

int main(void)
{
	int server_socket;
	int client_socket;
	int reuse_address = 1;
	struct sockaddr_in server_address;
	struct sockaddr_in client_address;
	socklen_t client_address_length = sizeof(client_address);
	char command[MESSAGE_LEN];
	char server_cwd[CWD_SIZE];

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
	server_address.sin_port = htons(SERVER_PORT);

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
	printf("cwd : %s\n", server_cwd);
	printf("Serveur en attente sur le port %d...\n", SERVER_PORT);

	client_socket = accept(server_socket, (struct sockaddr *)&client_address,
			       &client_address_length);
	if (client_socket < 0) {
		perror("accept impossible");
		close(server_socket);
		return 1;
	}
	puts("Client connecte.");

	{
		char cwd_response[CWD_RESPONSE_SIZE];
		int response_length = snprintf(cwd_response, sizeof(cwd_response),
					       "CWD %s\n", server_cwd);

		if (response_length < 0 ||
		    (size_t)response_length >= sizeof(cwd_response) ||
		    send_all(client_socket, cwd_response,
			     (size_t)response_length) < 0) {
			perror("Envoi du repertoire courant impossible");
			close(client_socket);
			close(server_socket);
			return 1;
		}
	}

	while (receive_line(client_socket, command, sizeof(command)) == 0) {
		uint64_t file_size;
		char file_name[FILE_NAME_LEN + 1];

		if (strcmp(command, "QUIT") == 0) {
			const char goodbye[] = "221 Goodbye\n";

			send_all(client_socket, goodbye, sizeof(goodbye) - 1);
			break;
		}
		if (strcmp(command, "LIST") == 0) {
			if (send_directory_listing(client_socket, server_cwd) < 0) {
				break;
			}
			continue;
		}
		if (parse_put_command(command, &file_size, file_name) < 0) {
			const char error_response[] = "500 Commande invalide\n";

			if (send_all(client_socket, error_response,
				     sizeof(error_response) - 1) < 0) {
				break;
			}
			continue;
		}
		if (receive_file(client_socket, file_name, file_size) < 0) {
			break;
		}
	}

	close(client_socket);
	close(server_socket);
	return 0;
}
