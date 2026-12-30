// Closes the sign-in window. Where the browser opened it in the same tab instead, goes back to the kiosk.
if (window.opener) window.close();
setTimeout(() => location.replace("/#mychart"), 300);
