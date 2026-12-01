# "app" is the C++ application: each call goes to its method_called function
import app

print("limit of the application:", app.get_compute_limit())
app.set_compute_limit(limit=30)
print("new limit:", app.get_compute_limit())

# an error of the application is a Python exception
try:
    app.set_compute_limit(limit="a lot")
except RuntimeError as e:
    print("refused:", e)


# called by the application, which gives the parameters by name
def primes(limit, reverse=False):
    found = [n for n in range(2, limit + 1) if all(n % d for d in range(2, int(n ** 0.5) + 1))]
    return found[::-1] if reverse else found
